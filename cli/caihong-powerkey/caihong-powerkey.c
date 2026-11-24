// SPDX-License-Identifier: GPL-2.0-only
/*
 * caihong-powerkey: the power key works as on a phone or tablet.
 *
 *   screen on  -> short press suspends;
 *   screen off -> the press only wakes the screen (GNOME's idle blank looks the
 *                 same as sleep, so suspending then would surprise the user).
 *
 * GNOME's power-button-action is 'nothing' and logind's HandlePowerKey is
 * 'ignore' (linux/rootfs/sleep), so this system service is the only one that acts
 * on the key. GNOME still sees the press as user activity and turns a blanked
 * screen back on itself.
 *
 * "Screen off" is the panel connector's DRM dpms state (card*-DSI-*), sampled
 * every 100 ms and again at the press: Off now, or Off within the last 0.7 s
 * (the compositor may already be turning it back on for this very press), means
 * the press is a wake. The press that wakes the system from suspend is ignored:
 * a resume shows as a jump between CLOCK_BOOTTIME and CLOCK_MONOTONIC.
 *
 * On the normal kernel, suspend happens on release of a short press (<1.5s),
 * with long presses left to logind. A camera-kernel /run marker instead selects
 * exclusive short-press lock/display-off or display-wake handling. That mode
 * preserves the configured long-press power-off action on release. It never
 * enters system sleep or deactivates the lock screen's authentication.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define BITS_PER_LONG (8 * sizeof(long))
#define NLONGS(n) (((n) + BITS_PER_LONG - 1) / BITS_PER_LONG)
#define TEST_BIT(b, a) (((a)[(b) / BITS_PER_LONG] >> ((b) % BITS_PER_LONG)) & 1)

#define SAMPLE_MS	100
#define OFF_GRACE_MS	700	/* Off this recently: the press is a wake */
#define RESUME_GRACE_MS	2000	/* presses this soon after a resume are the wake press */
#define SHORT_PRESS_MS	1500	/* held longer: a long press, logind's */

extern char **environ;

static volatile sig_atomic_t stop;
static int wake_keyboard = -1;

static int create_wake_keyboard(void)
{
	int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
	struct uinput_setup setup = { .id = { .bustype = BUS_VIRTUAL, .version = 1 } };
	if (fd < 0)
		return -1;
	if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 || ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0)
		goto fail;
	/* Standard keyboard capabilities allow the compositor to recognize activity.
	 * This device emits only KEY_WAKEUP, never text or an unlock operation. */
	for (int key = KEY_ESC; key <= KEY_MICMUTE; ++key)
		if (ioctl(fd, UI_SET_KEYBIT, key) < 0)
			goto fail;
	snprintf(setup.name, sizeof(setup.name), "Caihong display wake");
	if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0)
		goto fail;
	return fd;
fail:
	close(fd);
	return -1;
}

static void wake_desktop(void)
{
	struct input_event events[] = {
		{ .type = EV_KEY, .code = KEY_WAKEUP, .value = 1 },
		{ .type = EV_SYN, .code = SYN_REPORT },
		{ .type = EV_KEY, .code = KEY_WAKEUP, .value = 0 },
		{ .type = EV_SYN, .code = SYN_REPORT },
	};
	if (write(wake_keyboard, events, sizeof(events)) != sizeof(events))
		fprintf(stderr, "caihong-powerkey: wake event failed: %s\n", strerror(errno));
}

static void on_signal(int sig)
{
	(void)sig;
	stop = 1;
}

static long long now_ms(clockid_t clk)
{
	struct timespec ts;

	clock_gettime(clk, &ts);
	return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

/* time spent suspended so far: grows only across a suspend */
static long long sleep_offset_ms(void)
{
	return now_ms(CLOCK_BOOTTIME) - now_ms(CLOCK_MONOTONIC);
}

/* first line of a sysfs attribute, without the newline */
static int read_attr(const char *path, char *buf, size_t len)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t n;

	if (fd < 0)
		return -1;
	n = read(fd, buf, len - 1);
	close(fd);
	if (n < 0)
		return -1;
	buf[n] = 0;
	buf[strcspn(buf, "\n")] = 0;
	return 0;
}

/* 1 = panel off, 0 = on, -1 = no panel connector found */
static int panel_off(void)
{
	glob_t g;
	char buf[32];
	int ret = -1;
	size_t i;

	if (glob("/sys/class/drm/card*-DSI-*/dpms", 0, NULL, &g))
		return -1;
	for (i = 0; i < g.gl_pathc; i++) {
		if (read_attr(g.gl_pathv[i], buf, sizeof(buf)))
			continue;
		if (!strcmp(buf, "On"))
			ret = 0;	/* any panel on: the screen is on */
		else if (ret < 0)
			ret = 1;
	}
	globfree(&g);
	return ret;
}

/* The kernel may light the panel before this process reads the wake key. */
static int is_display_wake(int off, long long now, long long last_off,
                           long long resumed_at)
{
	return now - resumed_at < RESUME_GRACE_MS || off == 1 ||
	       now - last_off < OFF_GRACE_MS;
}

/* the event device of the PMIC power key (or else any with KEY_POWER) */
static int open_powerkey(void)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;
	char path[300], name[64];
	int fd, best = -1, best_named = 0;

	if (!d)
		return -1;
	while ((e = readdir(d))) {
		unsigned long keys[NLONGS(KEY_CNT)] = {0};
		int named;

		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
		if (fd < 0)
			continue;
		if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0 || !TEST_BIT(KEY_POWER, keys)) {
			close(fd);
			continue;
		}
		name[0] = 0;
		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		named = !strcmp(name, "pmic_pwrkey");
		if (best < 0 || (named && !best_named)) {
			if (best >= 0)
				close(best);
			best = fd;
			best_named = named;
			fprintf(stderr, "caihong-powerkey: power key on %s (%s)\n", path, name);
		} else {
			close(fd);
		}
	}
	closedir(d);
	return best;
}

static void suspend_now(int wake)
{
	char *argv[] = { "systemctl", "suspend", NULL };
	char *screen_helper = access("/usr/libexec/caihong-screen-off.py", X_OK) == 0
		? "/usr/libexec/caihong-screen-off.py"
		: "/usr/local/libexec/caihong-screen-off.py";
	/* The camera development kernel has an unresolved real-suspend regression.
	 * Its daily-use service publishes this RAM-only marker. Keep Power useful
	 * by asking the current desktop to blank, without entering system sleep.
	 */
	char *blank_argv[] = { "setpriv", "--reuid=1000", "--regid=1000", "--init-groups",
		"env", "XDG_RUNTIME_DIR=/run/user/1000",
		"DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus", "/usr/bin/python3",
		screen_helper, wake ? "wake" : "off", NULL };
	char **selected = access("/run/caihong-camera/no-system-sleep", F_OK) == 0
		? blank_argv : argv;
	pid_t pid;
	int st;

	if (posix_spawnp(&pid, selected[0], NULL, NULL, selected, environ)) {
		fprintf(stderr, "caihong-powerkey: cannot run %s\n", selected[0]);
		return;
	}
	waitpid(pid, &st, 0);
	if (wake && wake_keyboard >= 0)
		wake_desktop();
}

int main(void)
{
	struct sigaction sa = { .sa_handler = on_signal };
	long long last_off = -1000000, resumed_at = -1000000, offset, pressed_at = 0;
	int fd, ret = 0, armed = 0, press_wake = 0;
	int screen_only = access("/run/caihong-camera/no-system-sleep", F_OK) == 0;

	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	fd = open_powerkey();
	if (fd < 0) {
		fprintf(stderr, "caihong-powerkey: no KEY_POWER input device\n");
		return 1;   /* systemd restarts us */
	}
	/* Only the screen-only workaround owns the key exclusively. Otherwise
	 * GNOME also treats the same press as activity while we are locking it.
	 */
	if (screen_only && ioctl(fd, EVIOCGRAB, 1) < 0) {
		fprintf(stderr, "caihong-powerkey: cannot own screen-only key: %s\n", strerror(errno));
		close(fd);
		return 1;
	}
	if (screen_only && (wake_keyboard = create_wake_keyboard()) < 0) {
		fprintf(stderr, "caihong-powerkey: cannot create display wake keyboard: %s\n", strerror(errno));
		close(fd);
		return 1;
	}
	offset = sleep_offset_ms();

	while (!stop) {
		struct pollfd p = { .fd = fd, .events = POLLIN };
		struct input_event ev;
		long long now, off_now;
		int n = poll(&p, 1, SAMPLE_MS);

		if (n < 0 && errno != EINTR) {
			ret = 1;
			break;
		}
		now = now_ms(CLOCK_MONOTONIC);
		off_now = sleep_offset_ms();
		if (off_now - offset > 500) {
			resumed_at = now;
			armed = 0;
		}
		offset = off_now;
		if (panel_off() == 1)
			last_off = now;
		if (n <= 0)
			continue;
		if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) {
			fprintf(stderr, "caihong-powerkey: power key device gone\n");
			ret = 1;
			break;
		}
		while (read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
			if (ev.type != EV_KEY || ev.code != KEY_POWER)
				continue;
			if (screen_only) {
				if (ev.value == 1) {
					pressed_at = now_ms(CLOCK_MONOTONIC);
					press_wake = is_display_wake(panel_off(), pressed_at, last_off, resumed_at);
					armed = 1;
				} else if (ev.value == 0 && armed) {
					armed = 0;
					if (now_ms(CLOCK_MONOTONIC) - pressed_at < SHORT_PRESS_MS) {
						fprintf(stderr, "caihong-powerkey: %s\n", press_wake ? "display wake" : "lock and display off");
						suspend_now(press_wake);
					} else {
						/* Preserve the configured long-press power-off action. */
						pid_t pid;
						int st;
						char *argv[] = { "systemctl", "poweroff", NULL };
						if (!posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ))
							waitpid(pid, &st, 0);
					}
				}
				continue;
			}
			if (ev.value == 1) {            /* press: decide now, act on release */
				armed = 0;
				pressed_at = now;
				if (now - resumed_at < RESUME_GRACE_MS)
					fprintf(stderr, "caihong-powerkey: wake press after resume\n");
				else if (panel_off() == 1 || now - last_off < OFF_GRACE_MS)
					fprintf(stderr, "caihong-powerkey: screen off, wake only\n");
				else
					armed = 1;
			} else if (ev.value == 0 && armed) {
				armed = 0;
				if (now - pressed_at < SHORT_PRESS_MS) {
					fprintf(stderr, "caihong-powerkey: suspend\n");
					suspend_now(0);
				}
			}
		}
	}
	close(fd);
	if (wake_keyboard >= 0) {
		ioctl(wake_keyboard, UI_DEV_DESTROY);
		close(wake_keyboard);
	}
	return ret;
}
