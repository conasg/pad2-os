// SPDX-License-Identifier: GPL-2.0-only
/*
 * caihong-powerkey: tablet-style power key handling.
 *
 *   screen on  -> short press (<1.5 s) suspends via systemd;
 *   screen off -> short press only wakes the screen (GNOME's idle blank looks
 *                 the same as sleep, so suspending then would surprise the user).
 *
 * GNOME's power-button-action is 'nothing' and logind's HandlePowerKey is
 * 'ignore' (rootfs/sleep/logind-10-caihong.conf), leaving long presses to logind.
 *
 * "Screen off" is the panel connector's DRM dpms state (card*-DSI-*), sampled
 * every 100 ms and again on press: Off now, or Off within the last 0.7 s, means
 * the press is a wake. Presses within 2 s of a suspend resume (detected via a
 * jump between CLOCK_BOOTTIME and CLOCK_MONOTONIC) are ignored as wake presses.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/input.h>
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

#define SAMPLE_MS       100
#define OFF_GRACE_MS    700   /* Off this recently: the press is a wake */
#define RESUME_GRACE_MS 2000  /* presses this soon after resume are the wake press */
#define SHORT_PRESS_MS  1500  /* held longer: logind handles long press */

extern char **environ;
static volatile sig_atomic_t stop;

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

/* Time spent suspended so far: grows only across a suspend. */
static long long sleep_offset_ms(void)
{
	return now_ms(CLOCK_BOOTTIME) - now_ms(CLOCK_MONOTONIC);
}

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
			ret = 0;
		else if (ret < 0)
			ret = 1;
	}
	globfree(&g);
	return ret;
}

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
		if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0 ||
		    !TEST_BIT(KEY_POWER, keys)) {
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

static void suspend_now(void)
{
	char *argv[] = { "systemctl", "suspend", NULL };
	pid_t pid;
	int st;

	if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ)) {
		fprintf(stderr, "caihong-powerkey: cannot run systemctl suspend\n");
		return;
	}
	waitpid(pid, &st, 0);
}

int main(void)
{
	struct sigaction sa = { .sa_handler = on_signal };
	long long last_off = -1000000, resumed_at = -1000000, offset, pressed_at = 0;
	int fd, ret = 0, armed = 0;

	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	fd = open_powerkey();
	if (fd < 0) {
		fprintf(stderr, "caihong-powerkey: no KEY_POWER input device\n");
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
			if (ev.value == 1) {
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
					suspend_now();
				}
			}
		}
	}
	close(fd);
	return ret;
}
