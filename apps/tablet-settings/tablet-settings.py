#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Tablet Settings: everyday device settings for the OnePlus Pad 2 under Debian/GNOME.

User-facing only (diagnostics live in caihong-monitor). Pages:
- Startup: which system the boot menu starts by default; restart into OxygenOS.
- Battery: level, charging state and charger in plain words, health.
- About: device and software versions.

Privileged actions go through systemd units that polkit lets the logged-in user start
(linux/rootfs/bootnext/, all running /usr/local/sbin/caihong-boot against the UEFI menu's
saved entries): caihong-boot-default@{linux,android}, caihong-boot-restart@android,
caihong-boot-status (writes /run/caihong/boot-status). Nothing here runs as root.
"""
import json
import platform
import subprocess
import sys

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gio, GLib, Gtk  # noqa: E402

APP_ID = "io.github.caihong_boot.TabletSettings"
BAT = "/sys/class/power_supply/qcom-battmgr-bat"
USB = "/sys/class/power_supply/qcom-battmgr-usb"
BOOT_STATUS = "/run/caihong/boot-status"
# boot targets: (caihong-boot name, label)
BOOT_TARGETS = [("linux", "Debian (Linux)"), ("android", "OxygenOS")]


def read(path, default=None):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return default


def run_unit(unit, done=None):
    """Start a systemd unit (polkit allows the caihong-boot ones) without blocking the UI."""
    proc = Gio.Subprocess.new(["systemctl", "start", unit],
                              Gio.SubprocessFlags.STDERR_PIPE | Gio.SubprocessFlags.STDOUT_SILENCE)

    def finished(p, res):
        try:
            _, _, err = p.communicate_utf8_finish(res)
            ok = p.get_successful()
        except GLib.Error as e:
            ok, err = False, e.message
        if done:
            done(ok, (err or "").strip())

    proc.communicate_utf8_async(None, None, finished)


def boot_status():
    """{'default': 'android'|'linux'|None, 'timeout': int} from the status file, or None.

    The file is the UEFI menu's saved-entry store as boot-store-tool --list reports it;
    the menu starts the first entry in its order."""
    try:
        st = json.loads(read(BOOT_STATUS) or "")
        first = st["entries"][0]["kind"]
    except (ValueError, KeyError, IndexError, TypeError):
        return None
    kinds = {"android": "android", "efi": "linux", "linux": "linux"}
    return {"default": kinds.get(first), "timeout": st.get("timeout", 5)}


class StartupPage(Adw.PreferencesPage):
    def __init__(self, window):
        super().__init__(title="Startup", icon_name="system-reboot-symbolic")
        self.window = window
        self.updating = False

        group = Adw.PreferencesGroup(
            title="Start up with",
            description="The boot menu starts this system unless you pick another one in time.")
        self.add(group)
        self.combo = Adw.ComboRow(title="Default system")
        self.combo.set_model(Gtk.StringList.new([label for _, label in BOOT_TARGETS]))
        self.combo.connect("notify::selected", self.on_default_changed)
        group.add(self.combo)

        group2 = Adw.PreferencesGroup()
        self.add(group2)
        row = Adw.ActionRow(title="Restart into OxygenOS",
                            subtitle="Starts OxygenOS once; the default system stays as it is")
        button = Gtk.Button(label="Restart…", valign=Gtk.Align.CENTER)
        button.add_css_class("destructive-action")
        button.connect("clicked", self.on_restart)
        row.add_suffix(button)
        group2.add(row)

        self.refresh()

    def refresh(self):
        # ask the root helper for a fresh status, then show it
        run_unit("caihong-boot-status.service", lambda ok, err: self.show_status())
        self.show_status()

    def show_status(self):
        st = boot_status()
        self.combo.set_sensitive(st is not None)
        if st is None:
            self.combo.set_subtitle("Boot menu status not available")
            return
        current = st["default"]
        names = [name for name, _ in BOOT_TARGETS]
        self.updating = True
        if current in names:
            self.combo.set_selected(names.index(current))
        self.updating = False
        self.combo.set_subtitle(f"The boot menu waits {st['timeout']} seconds")

    def on_default_changed(self, combo, _pspec):
        if self.updating:
            return
        target = BOOT_TARGETS[combo.get_selected()][0]

        def done(ok, err):
            if ok:
                self.window.toast(f"{BOOT_TARGETS[combo.get_selected()][1]} will start by default")
            else:
                self.window.toast("Could not change the default")
                print(err, file=sys.stderr)
            self.refresh()

        run_unit(f"caihong-boot-default@{target}.service", done)

    def on_restart(self, _button):
        dialog = Adw.AlertDialog(
            heading="Restart into OxygenOS?",
            body="Unsaved work will be lost. OxygenOS starts this once, without the boot menu; "
                 "the default system does not change.")
        dialog.add_response("cancel", "Cancel")
        dialog.add_response("restart", "Restart")
        dialog.set_response_appearance("restart", Adw.ResponseAppearance.DESTRUCTIVE)
        dialog.set_default_response("cancel")
        dialog.set_close_response("cancel")

        def response(_d, resp):
            if resp == "restart":
                run_unit("caihong-boot-restart@android.service",
                         lambda ok, err: ok or self.window.toast("Could not restart"))

        dialog.connect("response", response)
        dialog.present(self.window)


class BatteryPage(Adw.PreferencesPage):
    def __init__(self):
        super().__init__(title="Battery", icon_name="battery-full-symbolic")
        group = Adw.PreferencesGroup()
        self.add(group)
        self.level = Adw.ActionRow(title="Charge")
        self.bar = Gtk.LevelBar(min_value=0, max_value=100, valign=Gtk.Align.CENTER, hexpand=True)
        self.bar.set_size_request(160, -1)
        self.level.add_suffix(self.bar)
        self.state = Adw.ActionRow(title="Status")
        self.charger = Adw.ActionRow(title="Power source")
        group.add(self.level)
        group.add(self.state)
        group.add(self.charger)

        group2 = Adw.PreferencesGroup(title="Battery")
        self.add(group2)
        self.health = Adw.ActionRow(title="Health")
        self.capacity = Adw.ActionRow(title="Capacity")
        group2.add(self.health)
        group2.add(self.capacity)

        self.update()
        GLib.timeout_add_seconds(5, self.update)

    def update(self):
        cap = read(f"{BAT}/capacity", "?")
        status = read(f"{BAT}/status", "Unknown")
        self.level.set_subtitle(f"{cap} %")
        try:
            self.bar.set_value(float(cap))
        except ValueError:
            pass

        online = read(f"{USB}/online", "0") == "1"
        usb_type = ""
        for word in (read(f"{USB}/usb_type", "") or "").split():
            if word.startswith("["):
                usb_type = word.strip("[]")
        try:
            watts = int(read(f"{BAT}/voltage_now", "0")) * int(read(f"{BAT}/current_instant", "0")) / 1e12
        except ValueError:
            watts = 0.0

        if not online:
            self.charger.set_subtitle("Battery")
        elif usb_type.startswith("PD"):
            self.charger.set_subtitle("USB-C charger (Power Delivery)")
        elif usb_type in ("DCP", "CDP"):
            self.charger.set_subtitle("USB charger")
        elif usb_type == "SDP":
            self.charger.set_subtitle("Computer USB port (charges slowly)")
        else:
            self.charger.set_subtitle("Plugged in")

        if status == "Charging":
            text = "Charging"
            if watts > 0.3:
                text += f", {watts:.1f} W into the battery"
            elif online and watts < -0.3:
                text = "Plugged in, but using more than the charger supplies"
        elif status == "Full":
            text = "Fully charged"
        elif status == "Discharging":
            text = "On battery"
        elif status == "Not charging":
            text = "Plugged in, not charging"
        else:
            text = status
        self.state.set_subtitle(text)

        self.health.set_subtitle(read(f"{BAT}/health", "Unknown"))
        try:
            full = int(read(f"{BAT}/charge_full_design", "0")) // 1000
            self.capacity.set_subtitle(f"{full:,} mAh")
        except ValueError:
            self.capacity.set_subtitle("Unknown")
        return True


class AboutPage(Adw.PreferencesPage):
    def __init__(self):
        super().__init__(title="About", icon_name="help-about-symbolic")
        group = Adw.PreferencesGroup()
        self.add(group)
        model = read("/proc/device-tree/model", "OnePlus Pad 2").replace("\x00", "")
        rows = [
            ("Device", "OnePlus Pad 2" if "caihong" in model.lower() else model),
            ("System", f"Debian {read('/etc/debian_version', '?')}, GNOME"),
            ("Linux", platform.release() + " (" + " ".join(platform.version().split()[:1]) + ")"),
        ]
        for title, value in rows:
            row = Adw.ActionRow(title=title, subtitle=value)
            row.set_subtitle_selectable(True)
            group.add(row)


class Window(Adw.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app, title="Tablet Settings", default_width=720, default_height=640)
        self.toasts = Adw.ToastOverlay()
        stack = Adw.ViewStack()
        stack.add_titled_with_icon(StartupPage(self), "startup", "Startup", "system-reboot-symbolic")
        stack.add_titled_with_icon(BatteryPage(), "battery", "Battery", "battery-full-symbolic")
        stack.add_titled_with_icon(AboutPage(), "about", "About", "help-about-symbolic")

        header = Adw.HeaderBar()
        header.set_title_widget(Adw.ViewSwitcher(stack=stack, policy=Adw.ViewSwitcherPolicy.WIDE))
        view = Adw.ToolbarView()
        view.add_top_bar(header)
        view.set_content(stack)
        self.toasts.set_child(view)
        self.set_content(self.toasts)

    def toast(self, text):
        self.toasts.add_toast(Adw.Toast(title=text, timeout=3))


class App(Adw.Application):
    def __init__(self):
        super().__init__(application_id=APP_ID, flags=Gio.ApplicationFlags.DEFAULT_FLAGS)

    def do_activate(self):
        win = self.props.active_window or Window(self)
        win.present()


if __name__ == "__main__":
    sys.exit(App().run(sys.argv))
