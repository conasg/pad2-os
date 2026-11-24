#!/usr/bin/python3
"""Request the normal session lock, then blank the display without suspend."""
import sys
import time
from gi.repository import Gio, GLib


def main():
    bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
    wake = len(sys.argv) > 1 and sys.argv[1] == 'wake'
    if not wake:
        system = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
        sessions = system.call_sync('org.freedesktop.login1', '/org/freedesktop/login1',
            'org.freedesktop.login1.Manager', 'ListSessions', None, None,
            Gio.DBusCallFlags.NONE, 5000, None).unpack()[0]
        paths = [p for _id, uid, _name, seat, p in sessions if uid == 1000 and seat == 'seat0']
        if not paths:
            raise RuntimeError('No local desktop session to lock')
        # logind's Lock signal calls GNOME's lock(false). Unlike ScreenSaver.Lock,
        # its reply does not wait for an animation event that may already be over.
        # Always request locking, including during a configured idle lock delay.
        for path in paths:
            system.call_sync('org.freedesktop.login1', path,
                'org.freedesktop.login1.Session', 'Lock', None, None,
                Gio.DBusCallFlags.NONE, 5000, None)
        deadline = time.monotonic() + 2
        while True:
            active = bus.call_sync('org.gnome.ScreenSaver', '/org/gnome/ScreenSaver',
                'org.gnome.ScreenSaver', 'GetActive', None, None,
                Gio.DBusCallFlags.NONE, 1000, None).unpack()[0]
            if active:
                break
            if time.monotonic() >= deadline:
                raise RuntimeError('GNOME did not activate the requested lock screen')
            time.sleep(.05)
    bus.call_sync('org.gnome.Mutter.DisplayConfig', '/org/gnome/Mutter/DisplayConfig',
        'org.freedesktop.DBus.Properties', 'Set',
        GLib.Variant('(ssv)', ('org.gnome.Mutter.DisplayConfig', 'PowerSaveMode',
                              GLib.Variant('i', 0 if wake else 3))),
        None, Gio.DBusCallFlags.NONE, 5000, None)


if __name__ == '__main__':
    main()
