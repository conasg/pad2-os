# SPDX-License-Identifier: GPL-2.0-or-later
"""Standard logind sleep notifications and a capture-drain delay inhibitor."""
import logging
import os

from gi.repository import Gio, GLib

LOG = logging.getLogger('camera.sleep')
BUS = 'org.freedesktop.login1'
PATH = '/org/freedesktop/login1'
INTERFACE = 'org.freedesktop.login1.Manager'


class SleepControl:
    def __init__(self, prepare):
        self.prepare = prepare
        self.bus = None
        self.subscription = None
        self.fd = None
        try:
            self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
            self.subscription = self.bus.signal_subscribe(
                BUS, INTERFACE, 'PrepareForSleep', PATH, None,
                Gio.DBusSignalFlags.NONE, self._signal)
            value = self.bus.call_sync(
                BUS, PATH, 'org.freedesktop.DBus.Properties', 'Get',
                GLib.Variant('(ss)', (INTERFACE, 'PreparingForSleep')),
                GLib.VariantType.new('(v)'), Gio.DBusCallFlags.NONE, 2000, None)
            if value.unpack()[0]:
                self.prepare(True)
        except GLib.Error:
            LOG.warning('System sleep notifications unavailable', exc_info=True)

    def _signal(self, _bus, _sender, _path, _interface, _name, parameters, *_):
        self.prepare(parameters.unpack()[0])

    def arm(self):
        if self.fd is not None or self.bus is None:
            return
        try:
            reply, descriptors = self.bus.call_with_unix_fd_list_sync(
                BUS, PATH, INTERFACE, 'Inhibit',
                GLib.Variant('(ssss)', ('sleep', 'Camera',
                                        'Pause capture before system sleep', 'delay')),
                GLib.VariantType.new('(h)'), Gio.DBusCallFlags.NONE, 2000,
                None, None)
            self.fd = descriptors.get(reply.unpack()[0])
        except GLib.Error:
            LOG.warning('Unable to delay sleep while closing capture', exc_info=True)

    def quiesced(self):
        if self.fd is not None:
            os.close(self.fd)
            self.fd = None

    def close(self):
        self.quiesced()
        if self.subscription is not None:
            self.bus.signal_unsubscribe(self.subscription)
            self.subscription = None

