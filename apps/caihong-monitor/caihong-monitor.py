#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# caihong-monitor: live engineering view of the OnePlus Pad 2 (caihong) under
# mainline Linux. GTK 4 + cairo, no dependencies beyond python3-gi.
#
#   caihong-monitor.py [--interval MS] [--log FILE.csv]
#
# Runs unprivileged (the pad user is in video and input, enough for DRM mode
# queries, vblank timing and evdev). Run as root for the debugfs parts:
# DPU state, qcom_stats, DDR residency, interconnect, clocks, regulators.
# Everything is read-only: no sysfs or debugfs file is ever written.
import argparse
import collections
import ctypes
import fcntl
import glob
import math
import os
import re
import select
import struct
import subprocess
import threading
import time

import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Gdk', '4.0')
from gi.repository import Gdk, Gio, GLib, Gtk  # noqa: E402

DBG = '/sys/kernel/debug'
QTIMER_HZ = 19.2e6            # qcom_stats and ddr_stats count in QTimer ticks


# ---------------------------------------------------------------- helpers

def rd(path, default=None):
    try:
        with open(path) as f:
            return f.read().strip()
    except (OSError, TypeError, ValueError):  # some sysfs reads fail oddly unprivileged
        return default


def rdi(path, default=None):
    v = rd(path)
    try:
        return int(v)
    except (TypeError, ValueError):
        return default


def uevent(path):
    out = {}
    for line in (rd(path, '') or '').splitlines():
        k, _, v = line.partition('=')
        out[k] = v
    return out


def bracketed(s):
    """'host [device]' -> 'device'."""
    if not s:
        return s
    m = re.search(r'\[([^\]]+)\]', s)
    return m.group(1) if m else s


def fmt_hms(sec):
    if sec is None or sec < 0:
        return '-'
    sec = int(sec)
    return '%d:%02d:%02d' % (sec // 3600, sec // 60 % 60, sec % 60)


def fmt(v, unit='', prec=2):
    if v is None:
        return '-'
    if isinstance(v, float):
        return ('%.*f' % (prec, v)) + (' ' + unit if unit else '')
    return str(v) + (' ' + unit if unit else '')


def _ioc(d, t, nr, size):
    return (d << 30) | (size << 16) | (ord(t) << 8) | nr


# ---------------------------------------------------------------- DRM ioctls

class ModeInfo(ctypes.Structure):
    _fields_ = [('clock', ctypes.c_uint32),
                ('hdisplay', ctypes.c_uint16), ('hsync_start', ctypes.c_uint16),
                ('hsync_end', ctypes.c_uint16), ('htotal', ctypes.c_uint16),
                ('hskew', ctypes.c_uint16),
                ('vdisplay', ctypes.c_uint16), ('vsync_start', ctypes.c_uint16),
                ('vsync_end', ctypes.c_uint16), ('vtotal', ctypes.c_uint16),
                ('vscan', ctypes.c_uint16),
                ('vrefresh', ctypes.c_uint32), ('flags', ctypes.c_uint32),
                ('type', ctypes.c_uint32), ('name', ctypes.c_char * 32)]

    def hz(self):
        if not self.htotal or not self.vtotal:
            return None
        return self.clock * 1000.0 / (self.htotal * self.vtotal)


class CardRes(ctypes.Structure):
    _fields_ = [('fb_id_ptr', ctypes.c_uint64), ('crtc_id_ptr', ctypes.c_uint64),
                ('connector_id_ptr', ctypes.c_uint64), ('encoder_id_ptr', ctypes.c_uint64),
                ('count_fbs', ctypes.c_uint32), ('count_crtcs', ctypes.c_uint32),
                ('count_connectors', ctypes.c_uint32), ('count_encoders', ctypes.c_uint32),
                ('min_width', ctypes.c_uint32), ('max_width', ctypes.c_uint32),
                ('min_height', ctypes.c_uint32), ('max_height', ctypes.c_uint32)]


class ModeCrtc(ctypes.Structure):
    _fields_ = [('set_connectors_ptr', ctypes.c_uint64), ('count_connectors', ctypes.c_uint32),
                ('crtc_id', ctypes.c_uint32), ('fb_id', ctypes.c_uint32),
                ('x', ctypes.c_uint32), ('y', ctypes.c_uint32),
                ('gamma_size', ctypes.c_uint32), ('mode_valid', ctypes.c_uint32),
                ('mode', ModeInfo)]


class GetConnector(ctypes.Structure):
    _fields_ = [('encoders_ptr', ctypes.c_uint64), ('modes_ptr', ctypes.c_uint64),
                ('props_ptr', ctypes.c_uint64), ('prop_values_ptr', ctypes.c_uint64),
                ('count_modes', ctypes.c_uint32), ('count_props', ctypes.c_uint32),
                ('count_encoders', ctypes.c_uint32), ('encoder_id', ctypes.c_uint32),
                ('connector_id', ctypes.c_uint32), ('connector_type', ctypes.c_uint32),
                ('connector_type_id', ctypes.c_uint32), ('connection', ctypes.c_uint32),
                ('mm_width', ctypes.c_uint32), ('mm_height', ctypes.c_uint32),
                ('subpixel', ctypes.c_uint32), ('pad', ctypes.c_uint32)]


DRM_IOCTL_MODE_GETRESOURCES = _ioc(3, 'd', 0xA0, ctypes.sizeof(CardRes))
DRM_IOCTL_MODE_GETCRTC = _ioc(3, 'd', 0xA1, ctypes.sizeof(ModeCrtc))
DRM_IOCTL_MODE_GETCONNECTOR = _ioc(3, 'd', 0xA7, ctypes.sizeof(GetConnector))
DRM_IOCTL_WAIT_VBLANK = _ioc(3, 'd', 0x3A, 24)
DRM_MODE_CONNECTOR_DSI = 16


class Drm:
    """Read-only KMS queries on the DSI card; works without DRM master."""

    def __init__(self):
        self.fd = None
        self.card = None
        self.crtcs = []
        self.connectors = []
        self.modes = []
        self.mm = (0, 0)
        for p in sorted(glob.glob('/sys/class/drm/card*-DSI-*')):
            self.card = os.path.basename(p).split('-')[0]
        if not self.card:
            return
        try:
            self.fd = os.open('/dev/dri/' + self.card, os.O_RDWR | os.O_CLOEXEC)
        except OSError:
            try:
                self.fd = os.open('/dev/dri/' + self.card, os.O_RDONLY | os.O_CLOEXEC)
            except OSError:
                return
        try:
            self._resources()
            self._dsi_modes()
        except OSError:
            pass

    @property
    def minor(self):
        return self.card[4:] if self.card else None

    def _resources(self):
        r = CardRes()
        fcntl.ioctl(self.fd, DRM_IOCTL_MODE_GETRESOURCES, r, True)
        crtcs = (ctypes.c_uint32 * r.count_crtcs)()
        conns = (ctypes.c_uint32 * r.count_connectors)()
        r2 = CardRes(crtc_id_ptr=ctypes.addressof(crtcs), count_crtcs=r.count_crtcs,
                     connector_id_ptr=ctypes.addressof(conns),
                     count_connectors=r.count_connectors)
        fcntl.ioctl(self.fd, DRM_IOCTL_MODE_GETRESOURCES, r2, True)
        self.crtcs = list(crtcs)
        self.connectors = list(conns)

    def _dsi_modes(self):
        # One probe at start-up only; GETCONNECTOR with count_modes=0 re-probes.
        for cid in self.connectors:
            c = GetConnector(connector_id=cid)
            fcntl.ioctl(self.fd, DRM_IOCTL_MODE_GETCONNECTOR, c, True)
            if c.connector_type != DRM_MODE_CONNECTOR_DSI:
                continue
            n = c.count_modes
            modes = (ModeInfo * max(n, 1))()
            c2 = GetConnector(connector_id=cid, modes_ptr=ctypes.addressof(modes),
                              count_modes=n)
            fcntl.ioctl(self.fd, DRM_IOCTL_MODE_GETCONNECTOR, c2, True)
            self.modes = [modes[i] for i in range(min(n, c2.count_modes))]
            self.mm = (c2.mm_width, c2.mm_height)

    def active(self):
        """(crtc index, crtc id, fb id, ModeInfo) of the first active crtc."""
        if self.fd is None:
            return None
        for i, cid in enumerate(self.crtcs):
            m = ModeCrtc(crtc_id=cid)
            try:
                fcntl.ioctl(self.fd, DRM_IOCTL_MODE_GETCRTC, m, True)
            except OSError:
                continue
            if m.mode_valid:
                return i, cid, m.fb_id, m.mode
        return None

    def wait_vblank(self, crtc_index, relative):
        """Blocks until `relative` vblanks from now; returns (seq, t_seconds)."""
        typ = 0x1  # _DRM_VBLANK_RELATIVE
        if crtc_index == 1:
            typ |= 0x20000000  # _DRM_VBLANK_SECONDARY
        elif crtc_index > 1:
            typ |= (crtc_index << 1) & 0x3e  # _DRM_VBLANK_HIGH_CRTC_SHIFT
        buf = bytearray(struct.pack('IIqq', typ, relative, 0, 0))
        fcntl.ioctl(self.fd, DRM_IOCTL_WAIT_VBLANK, buf, True)
        _, seq, sec, usec = struct.unpack('IIqq', buf)
        return seq, sec + usec / 1e6


class VblankMeter(threading.Thread):
    """Times every vblank of the active crtc. Keeps the vblank irq enabled while
    running, so it is opt-in."""

    def __init__(self, drm):
        super().__init__(daemon=True)
        self.drm = drm
        self.stamps = collections.deque(maxlen=1024)
        self.enabled = threading.Event()
        self.lock = threading.Lock()
        self.error = None

    def run(self):
        while True:
            self.enabled.wait()
            a = self.drm.active()
            if not a:
                time.sleep(1)
                continue
            try:
                seq, t = self.drm.wait_vblank(a[0], 1)
            except OSError as e:
                self.error = str(e)
                time.sleep(1)
                continue
            with self.lock:
                self.stamps.append((seq, t))

    def stats(self, window=1.0):
        with self.lock:
            st = list(self.stamps)
        if len(st) < 3:
            return None
        tend = st[-1][1]
        st = [s for s in st if s[1] >= tend - window] or st[-3:]
        iv = [(b[1] - a[1]) * 1000.0 for a, b in zip(st, st[1:])
              if b[0] - a[0] == 1]
        if not iv:
            return None
        dseq = st[-1][0] - st[0][0]
        dt = st[-1][1] - st[0][1]
        mean = sum(iv) / len(iv)
        sd = math.sqrt(sum((x - mean) ** 2 for x in iv) / len(iv))
        return {'hz': dseq / dt if dt > 0 else None, 'mean': mean,
                'min': min(iv), 'max': max(iv), 'sd': sd, 'n': len(iv),
                'age': time.clock_gettime(time.CLOCK_MONOTONIC) - tend}


# ---------------------------------------------------------------- evdev

EV_SYN, EV_KEY, EV_ABS, EV_MSC, EV_SW = 0, 1, 3, 4, 5
SYN_REPORT, SYN_DROPPED = 0, 3
ABS_MT_SLOT, ABS_MT_TOUCH_MAJOR, ABS_MT_TOUCH_MINOR = 0x2f, 0x30, 0x31
ABS_MT_WIDTH_MAJOR, ABS_MT_ORIENTATION = 0x32, 0x34
ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TOOL_TYPE = 0x35, 0x36, 0x37
ABS_MT_TRACKING_ID, ABS_MT_PRESSURE, ABS_MT_DISTANCE = 0x39, 0x3a, 0x3b
ABS_NAMES = {0x00: 'ABS_X', 0x01: 'ABS_Y', 0x18: 'ABS_PRESSURE', 0x2f: 'MT_SLOT',
             0x30: 'MT_TOUCH_MAJOR', 0x31: 'MT_TOUCH_MINOR', 0x32: 'MT_WIDTH_MAJOR',
             0x33: 'MT_WIDTH_MINOR', 0x34: 'MT_ORIENTATION', 0x35: 'MT_POSITION_X',
             0x36: 'MT_POSITION_Y', 0x37: 'MT_TOOL_TYPE', 0x39: 'MT_TRACKING_ID',
             0x3a: 'MT_PRESSURE', 0x3b: 'MT_DISTANCE'}
KEY_NAMES = {114: 'VOLUMEDOWN', 115: 'VOLUMEUP', 116: 'POWER', 330: 'BTN_TOUCH',
             325: 'BTN_TOOL_FINGER', 320: 'BTN_TOOL_PEN', 321: 'BTN_TOOL_RUBBER',
             331: 'BTN_STYLUS', 332: 'BTN_STYLUS2', 0x2c2: 'KEY_WAKEUP_GESTURE'}
SW_NAMES = {0: 'SW_LID', 1: 'SW_TABLET_MODE', 2: 'SW_HEADPHONE_INSERT'}
EVENT_FMT = 'qqHHi'
EVENT_SIZE = struct.calcsize(EVENT_FMT)


def eviocgname(fd):
    buf = bytearray(256)
    try:
        n = fcntl.ioctl(fd, _ioc(2, 'E', 0x06, 256), buf, True)
    except OSError:
        return '?'
    return buf[:max(n - 1, 0)].decode(errors='replace')


def eviocgbit(fd, ev, nbytes):
    buf = bytearray(nbytes)
    try:
        fcntl.ioctl(fd, _ioc(2, 'E', 0x20 + ev, nbytes), buf, True)
    except OSError:
        return set()
    return {i for i in range(nbytes * 8) if buf[i // 8] >> (i % 8) & 1}


def eviocgabs(fd, code):
    buf = bytearray(24)
    fcntl.ioctl(fd, _ioc(2, 'E', 0x40 + code, 24), buf, True)
    return dict(zip(('value', 'min', 'max', 'fuzz', 'flat', 'res'),
                    struct.unpack('6i', buf)))


class InputReader(threading.Thread):
    """Passive (non-grabbing) reader of every evdev node: multitouch state and
    a log of key/switch events."""

    def __init__(self):
        super().__init__(daemon=True)
        self.lock = threading.Lock()
        self.devs = {}           # fd -> dict(path, name, abs, touch)
        self.touch_fd = None
        self.slots = {}          # slot -> contact dict
        self.cur_slot = 0
        self.trails = collections.defaultdict(lambda: collections.deque(maxlen=120))
        self.frames = collections.deque(maxlen=2048)  # frame timestamps
        self.frame_total = 0
        self.dropped = 0
        self.max_contacts = 0
        self.log = collections.deque(maxlen=200)
        self.errors = []
        for path in sorted(glob.glob('/dev/input/event*'),
                           key=lambda p: int(re.sub(r'\D', '', p) or 0)):
            try:
                fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_CLOEXEC)
            except OSError as e:
                self.errors.append('%s: %s' % (path, e.strerror))
                continue
            absc = eviocgbit(fd, EV_ABS, 8)
            info = {'path': path, 'name': eviocgname(fd), 'abs': {},
                    'keys': eviocgbit(fd, EV_KEY, 96), 'sw': eviocgbit(fd, EV_SW, 4)}
            for c in sorted(absc):
                try:
                    info['abs'][c] = eviocgabs(fd, c)
                except OSError:
                    pass
            self.devs[fd] = info
            if ABS_MT_POSITION_X in absc and self.touch_fd is None:
                self.touch_fd = fd

    def touch_info(self):
        return self.devs.get(self.touch_fd)

    def run(self):
        fds = list(self.devs)
        while fds:
            r, _, _ = select.select(fds, [], [], 1.0)
            for fd in r:
                try:
                    data = os.read(fd, EVENT_SIZE * 64)
                except BlockingIOError:
                    continue
                except OSError:
                    fds.remove(fd)
                    continue
                for off in range(0, len(data) - EVENT_SIZE + 1, EVENT_SIZE):
                    sec, usec, typ, code, val = struct.unpack_from(EVENT_FMT, data, off)
                    self._event(fd, sec + usec / 1e6, typ, code, val)

    def _event(self, fd, t, typ, code, val):
        with self.lock:
            if fd == self.touch_fd:
                if typ == EV_ABS:
                    if code == ABS_MT_SLOT:
                        self.cur_slot = val
                        return
                    s = self.slots.setdefault(self.cur_slot, {'id': -1})
                    if code == ABS_MT_TRACKING_ID:
                        if val < 0:
                            self.slots.pop(self.cur_slot, None)
                        else:
                            s.clear()
                            s.update(id=val, t0=t, n=0)
                    elif code in ABS_NAMES:
                        s[code] = val
                    return
                if typ == EV_SYN and code == SYN_REPORT:
                    self.frames.append(t)
                    self.frame_total += 1
                    now = time.monotonic()
                    live = [s for s in self.slots.values() if s.get('id', -1) >= 0]
                    self.max_contacts = max(self.max_contacts, len(live))
                    for s in live:
                        s['n'] = s.get('n', 0) + 1
                        if ABS_MT_POSITION_X in s and ABS_MT_POSITION_Y in s:
                            self.trails[s['id']].append(
                                (now, s[ABS_MT_POSITION_X], s[ABS_MT_POSITION_Y]))
                    return
                if typ == EV_SYN and code == SYN_DROPPED:
                    self.dropped += 1
                    return
            if typ == EV_KEY and val != 2:
                name = self.devs[fd]['name']
                self.log.append('%s  %-22s %-18s %s' % (
                    time.strftime('%H:%M:%S'), name[:22],
                    KEY_NAMES.get(code, 'KEY_%d' % code), 'down' if val else 'up'))
            elif typ == EV_SW:
                self.log.append('%s  %-22s %-18s %d' % (
                    time.strftime('%H:%M:%S'), self.devs[fd]['name'][:22],
                    SW_NAMES.get(code, 'SW_%d' % code), val))

    def snapshot(self):
        with self.lock:
            now = time.monotonic()
            for k in [k for k, tr in self.trails.items() if not tr or now - tr[-1][0] > 2]:
                del self.trails[k]
            fr = list(self.frames)
            contacts = [dict(s, slot=k) for k, s in sorted(self.slots.items())
                        if s.get('id', -1) >= 0]
            trails = {k: list(v) for k, v in self.trails.items()}
            return contacts, trails, fr, list(self.log)


# ---------------------------------------------------------------- background polls

class WifiPoller(threading.Thread):
    def __init__(self):
        super().__init__(daemon=True)
        self.iface = None
        for p in glob.glob('/sys/class/net/*/wireless'):
            self.iface = p.split('/')[4]
        self.info = {}

    def run(self):
        while self.iface:
            info = {}
            try:
                out = subprocess.run(['iw', 'dev', self.iface, 'link'], capture_output=True,
                                     text=True, timeout=3).stdout
            except (OSError, subprocess.TimeoutExpired):
                out = ''
            for line in out.splitlines():
                line = line.strip()
                if line.startswith('Connected to'):
                    info['bssid'] = line.split()[2]
                elif ':' in line:
                    k, _, v = line.partition(':')
                    info[k.strip()] = v.strip()
            if not out.strip() or 'Not connected' in out:
                info = {'state': 'not connected'}
            self.info = info
            time.sleep(2)


class PowerProfile:
    def __init__(self):
        self.proxy = None
        for name, path in (('org.freedesktop.UPower.PowerProfiles',
                            '/org/freedesktop/UPower/PowerProfiles'),
                           ('net.hadess.PowerProfiles', '/net/hadess/PowerProfiles')):
            try:
                p = Gio.DBusProxy.new_for_bus_sync(Gio.BusType.SYSTEM, Gio.DBusProxyFlags.NONE,
                                                   None, name, path, name, None)
                if p.get_name_owner():
                    self.proxy = p
                    break
            except GLib.Error:
                pass

    def get(self):
        if not self.proxy:
            return None, None
        a = self.proxy.get_cached_property('ActiveProfile')
        d = self.proxy.get_cached_property('PerformanceDegraded')
        return (a.unpack() if a else None), (d.unpack() if d else None)


# ---------------------------------------------------------------- sampler

class Sampler:
    def __init__(self):
        self.root = os.access(DBG + '/qcom_stats', os.R_OK)
        self.prev = {}
        self.prev_t = None
        self.drm = Drm()
        self.vbl = VblankMeter(self.drm)
        self.vbl.start()
        self.inp = InputReader()
        self.inp.start()
        self.wifi = WifiPoller()
        self.wifi.start()
        self.pp = PowerProfile()
        self.ncpu = os.cpu_count()
        self.drm_fds = []
        self.drm_fds_t = 0
        self.thermal = []
        for z in sorted(glob.glob('/sys/class/thermal/thermal_zone*'),
                        key=lambda p: int(p.rsplit('e', 1)[1])):
            self.thermal.append((rd(z + '/type', z), z + '/temp'))
        self.dri_dbg = '%s/dri/%s' % (DBG, self.drm.minor) if self.drm.minor else None
        self.static = self._static()

    def _static(self):
        s = {}
        for k in ('machine', 'family', 'soc_id', 'revision', 'serial_number'):
            s['soc.' + k] = rd('/sys/devices/soc0/' + k)
        s['kernel'] = rd('/proc/version')
        s['cmdline'] = rd('/proc/cmdline')
        s['model'] = rd('/proc/device-tree/model', '').rstrip('\0')
        return s

    # Each source fills d (flat dict); numbers are charted and CSV-logged.
    def sample(self):
        t = time.monotonic()
        dt = t - self.prev_t if self.prev_t else None
        d = {'t': t}
        for fn in (self._power, self._cpu, self._gpu, self._thermal, self._display,
                   self._usb, self._sys, self._net, self._qcom, self._irq, self._touch):
            try:
                fn(d, dt)
            except Exception as e:  # keep the other sources going
                d['err.' + fn.__name__] = repr(e)
        self.prev_t = t
        return d

    def _delta(self, key, val, dt):
        """Rate of change of a counter since the previous sample."""
        old = self.prev.get(key)
        self.prev[key] = val
        if old is None or dt is None or dt <= 0 or val < old:
            return None
        return (val - old) / dt

    def _power(self, d, dt):
        b = uevent('/sys/class/power_supply/qcom-battmgr-bat/uevent')
        u = uevent('/sys/class/power_supply/qcom-battmgr-usb/uevent')
        w = {'POWER_SUPPLY_ONLINE': rd('/sys/class/power_supply/qcom-battmgr-wls/online')}
        d['bat.raw'] = b
        d['usb.raw'] = u

        def num(src, k, scale):
            v = src.get('POWER_SUPPLY_' + k)
            try:
                return int(v) / scale
            except (TypeError, ValueError):
                return None
        d['bat.status'] = b.get('POWER_SUPPLY_STATUS')
        d['bat.charge_type'] = b.get('POWER_SUPPLY_CHARGE_TYPE')
        d['bat.health'] = b.get('POWER_SUPPLY_HEALTH')
        d['bat.V'] = num(b, 'VOLTAGE_NOW', 1e6)
        d['bat.Vocv'] = num(b, 'VOLTAGE_OCV', 1e6)
        d['bat.Vmax'] = num(b, 'VOLTAGE_MAX', 1e6)
        d['bat.mA'] = num(b, 'CURRENT_NOW', 1e3)
        d['bat.W'] = num(b, 'POWER_NOW', 1e6)
        if d['bat.W'] is None and d['bat.V'] is not None and d['bat.mA'] is not None:
            d['bat.W'] = d['bat.V'] * d['bat.mA'] / 1e3
        d['bat.pct'] = num(b, 'CAPACITY', 1)
        d['bat.temp'] = num(b, 'TEMP', 10)
        d['bat.mAh'] = num(b, 'CHARGE_NOW', 1e3)
        d['bat.mAh_full'] = num(b, 'CHARGE_FULL', 1e3)
        d['bat.mAh_design'] = num(b, 'CHARGE_FULL_DESIGN', 1e3)
        d['bat.Rint_mohm'] = num(b, 'INTERNAL_RESISTANCE', 1e3)
        d['bat.soh'] = num(b, 'STATE_OF_HEALTH', 1)
        d['bat.cycles'] = num(b, 'CYCLE_COUNT', 1)
        d['bat.ttf'] = num(b, 'TIME_TO_FULL_AVG', 1) or num(b, 'TIME_TO_FULL_NOW', 1)
        d['bat.tte'] = num(b, 'TIME_TO_EMPTY_AVG', 1) or num(b, 'TIME_TO_EMPTY_NOW', 1)
        if d['bat.mAh'] is not None and d['bat.Vocv']:
            d['bat.Wh'] = d['bat.mAh'] * d['bat.Vocv'] / 1e3
        if d['bat.mA'] is not None and d['bat.mAh_full']:
            d['bat.C'] = d['bat.mA'] / d['bat.mAh_full']
        d['usb.online'] = num(u, 'ONLINE', 1)
        d['usb.V'] = num(u, 'VOLTAGE_NOW', 1e6)
        d['usb.Vmax'] = num(u, 'VOLTAGE_MAX', 1e6)
        d['usb.mA'] = num(u, 'CURRENT_NOW', 1e3)
        d['usb.mA_max'] = num(u, 'CURRENT_MAX', 1e3)
        d['usb.mA_limit'] = num(u, 'INPUT_CURRENT_LIMIT', 1e3)
        d['usb.type'] = bracketed(u.get('POWER_SUPPLY_USB_TYPE'))
        usb_w = 0.0
        if d['usb.online'] and d['usb.V'] is not None and d['usb.mA'] is not None:
            usb_w = d['usb.V'] * d['usb.mA'] / 1e3
        d['usb.W'] = usb_w
        d['wls.online'] = num(w, 'ONLINE', 1)
        # battmgr reports battery current positive while charging.
        if d['bat.W'] is not None:
            d['sys.W'] = usb_w - d['bat.W']

    def _cpu(self, d, dt):
        pols = []
        for p in sorted(glob.glob('/sys/devices/system/cpu/cpufreq/policy*'),
                        key=lambda p: int(p[-1])):
            name = os.path.basename(p)
            pol = {'name': name,
                   'cpus': rd(p + '/affected_cpus', ''),
                   'cur': rdi(p + '/scaling_cur_freq'),
                   'hw': rdi(p + '/cpuinfo_cur_freq'),
                   'avg': rdi(p + '/cpuinfo_avg_freq'),
                   'min': rdi(p + '/scaling_min_freq'),
                   'max': rdi(p + '/scaling_max_freq'),
                   'hwmin': rdi(p + '/cpuinfo_min_freq'),
                   'hwmax': rdi(p + '/cpuinfo_max_freq'),
                   'gov': rd(p + '/scaling_governor'),
                   'driver': rd(p + '/scaling_driver'),
                   'boost': rd(p + '/boost'),
                   'trans': rdi(p + '/stats/total_trans')}
            pols.append(pol)
            d['cpu.%s.MHz' % name] = (pol['cur'] or 0) / 1e3
            d['cpu.%s.trans_s' % name] = self._delta('trans.' + name, pol['trans'] or 0, dt)
        d['cpu.policies'] = pols
        # Utilisation from /proc/stat.
        util = {}
        with open('/proc/stat') as f:
            for line in f:
                if not line.startswith('cpu'):
                    if line.startswith('ctxt'):
                        d['sys.ctxt_s'] = self._delta('ctxt', int(line.split()[1]), dt)
                    elif line.startswith('intr'):
                        d['sys.intr_s'] = self._delta('intr', int(line.split()[1]), dt)
                    continue
                f_ = line.split()
                vals = list(map(int, f_[1:9]))
                idle = vals[3] + vals[4]
                tot = sum(vals)
                old = self.prev.get('stat.' + f_[0])
                self.prev['stat.' + f_[0]] = (idle, tot)
                if old and tot > old[1]:
                    util[f_[0]] = 100.0 * (1 - (idle - old[0]) / (tot - old[1]))
        for k, v in util.items():
            d['util.' + k] = v
        for pol in pols:
            cs = [int(c) for c in pol['cpus'].split()]
            us = [util.get('cpu%d' % c) for c in cs]
            us = [u for u in us if u is not None]
            d['util.%s' % pol['name']] = sum(us) / len(us) if us else None
        # cpuidle residency.
        for c in range(self.ncpu):
            for s in sorted(glob.glob('/sys/devices/system/cpu/cpu%d/cpuidle/state*' % c)):
                n = os.path.basename(s)
                us = rdi(s + '/time', 0)
                r = self._delta('idle.%d.%s' % (c, n), us, dt)
                d['idle.%d.%s' % (c, n)] = None if r is None else min(r / 1e4, 100.0)
                d['idle.name.' + n] = rd(s + '/name', n)
        for c in range(self.ncpu):
            d['cpu%d.online' % c] = rd('/sys/devices/system/cpu/cpu%d/online' % c, '1')

    def _gpu(self, d, dt):
        g = '/sys/class/devfreq/3d00000.gpu'
        d['gpu.MHz'] = (rdi(g + '/cur_freq') or 0) / 1e6
        d['gpu.target_MHz'] = (rdi(g + '/target_freq') or 0) / 1e6
        d['gpu.gov'] = rd(g + '/governor')
        d['gpu.min_MHz'] = (rdi(g + '/min_freq') or 0) / 1e6
        d['gpu.max_MHz'] = (rdi(g + '/max_freq') or 0) / 1e6
        d['gpu.opps'] = [int(x) / 1e6 for x in (rd(g + '/available_frequencies', '') or '').split()]
        u = '/sys/class/devfreq/1d84000.ufshc'
        d['ufs.MHz'] = (rdi(u + '/cur_freq') or 0) / 1e6
        # GPU busy from DRM fdinfo (drm-engine-gpu ns summed over clients).
        now = time.monotonic()
        if now - self.drm_fds_t > 10:
            self.drm_fds_t = now
            fds = []
            for pid in os.listdir('/proc'):
                if not pid.isdigit():
                    continue
                try:
                    for fd in os.listdir('/proc/%s/fd' % pid):
                        try:
                            if os.readlink('/proc/%s/fd/%s' % (pid, fd)).startswith('/dev/dri/'):
                                fds.append((pid, fd))
                        except OSError:
                            pass
                except OSError:
                    pass
            self.drm_fds = fds
        clients = {}
        for pid, fd in self.drm_fds:
            info = {}
            for line in (rd('/proc/%s/fdinfo/%s' % (pid, fd), '') or '').splitlines():
                k, _, v = line.partition(':')
                info[k] = v.strip()
            cid = info.get('drm-client-id')
            if cid and 'drm-engine-gpu' in info:
                comm = rd('/proc/%s/comm' % pid, pid)
                clients[cid] = (comm, int(info['drm-engine-gpu'].split()[0]),
                                info.get('drm-resident-memory', ''))
        busy = 0.0
        per = []
        seen = self.prev.setdefault('gpu.clients', {})
        for cid, (comm, ns, mem) in clients.items():
            old = seen.get(cid)
            seen[cid] = ns
            if old is not None and dt and ns >= old:
                pct = 100.0 * (ns - old) / (dt * 1e9)
                busy += pct
                per.append((comm, cid, pct, mem))
        for cid in list(seen):
            if cid not in clients:
                del seen[cid]
        d['gpu.busy'] = min(busy, 100.0) if dt else None
        d['gpu.clients'] = sorted(per, key=lambda x: -x[2])

    def _thermal(self, d, dt):
        zones = []
        for name, path in self.thermal:
            v = rdi(path)
            if v is None:
                continue
            zones.append((name, v / 1000.0))
        d['thermal.zones'] = zones

        def mx(pat):
            vs = [v for n, v in zones if re.match(pat, n)]
            return max(vs) if vs else None
        d['temp.cpu'] = mx(r'cpu\d')
        d['temp.cpuss'] = mx(r'cpuss')
        d['temp.gpu'] = mx(r'gpuss')
        d['temp.ddr'] = mx(r'ddr')
        d['temp.nsp'] = mx(r'nsp')
        d['temp.pmic'] = mx(r'pm8550')
        d['temp.modem'] = mx(r'modem')
        d['temp.wifi'] = None
        for hw in glob.glob('/sys/class/hwmon/hwmon*'):
            if rd(hw + '/name') == 'ath12k_hwmon':
                v = rdi(hw + '/temp1_input')
                d['temp.wifi'] = v / 1000.0 if v is not None else None
        d['temp.max'] = max((v for _, v in zones), default=None)
        cool = []
        for c in sorted(glob.glob('/sys/class/thermal/cooling_device*'),
                        key=lambda p: int(p.rsplit('e', 1)[1])):
            cool.append((rd(c + '/type'), rdi(c + '/cur_state'), rdi(c + '/max_state')))
        d['thermal.cooling'] = cool

    def _display(self, d, dt):
        a = self.drm.active()
        if a:
            idx, cid, fb, m = a
            d['disp.crtc'] = cid
            d['disp.crtc_index'] = idx
            d['disp.fb'] = fb
            d['disp.mode'] = m
            d['disp.Hz'] = m.hz()
            d['disp.vtotal'] = m.vtotal
        bl = glob.glob('/sys/class/backlight/*')
        if bl:
            b = bl[0]
            d['bl.name'] = os.path.basename(b)
            d['bl.raw'] = rdi(b + '/brightness')
            d['bl.actual'] = rdi(b + '/actual_brightness')
            d['bl.max'] = rdi(b + '/max_brightness')
            d['bl.power'] = rdi(b + '/bl_power')
            d['bl.scale'] = rd(b + '/scale')
            if d['bl.actual'] is not None and d['bl.max']:
                d['bl.pct'] = 100.0 * d['bl.actual'] / d['bl.max']
        con = glob.glob('/sys/class/drm/card*-DSI-*')
        if con:
            d['disp.status'] = rd(con[0] + '/status')
            d['disp.dpms'] = rd(con[0] + '/dpms')
            d['disp.enabled'] = rd(con[0] + '/enabled')
        d['disp.seamless_vfp'] = rd('/sys/module/msm/parameters/dpu_seamless_vfp')
        st = self.vbl.stats() if self.vbl.enabled.is_set() else None
        if st:
            d['vbl.Hz'] = st['hz']
            d['vbl.ms'] = st['mean']
            d['vbl.min'] = st['min']
            d['vbl.max'] = st['max']
            d['vbl.sd'] = st['sd']
        if self.dri_dbg and self.root:
            s = rd(self.dri_dbg + '/crtc-0/status', '') or ''
            m = re.search(r'vblank fps:(\d+) count:(\d+) total:(\d+)ms total_framecount:(\d+)', s)
            if m:
                d['disp.commit_fps'] = int(m.group(1))
                d['disp.framecount'] = int(m.group(4))
            d['disp.core_clk_MHz'] = (rdi(self.dri_dbg + '/debug/core_perf/core_clk_rate') or 0) / 1e6
            d['disp.vrr_range'] = (rd(self.dri_dbg + '/DSI-1/vrr_range', '') or '').replace('\n', ', ')
            st = rd(self.dri_dbg + '/state', '') or ''
            planes = []
            for blk in re.split(r'\n(?=plane\[)', st):
                if blk.startswith('plane[') and 'crtc=crtc' in blk:
                    nm = blk.split(':', 1)[1].split('\n', 1)[0].strip()
                    fm = re.search(r'format=(\S+)', blk)
                    by = re.search(r'allocated by = (\S+)', blk)
                    sz = re.search(r'crtc-pos=(\S+)', blk)
                    sspp = sorted(set(re.findall(r'sspp\[\d\]=(\S+)', blk)))
                    planes.append('%s %s %s %s %s' % (
                        nm, fm.group(1) if fm else '?', sz.group(1) if sz else '',
                        by.group(1) if by else '?', ','.join(sspp)))
            d['disp.planes'] = planes

    def _usb(self, d, dt):
        tc = {}
        for k in ('data_role', 'power_role', 'orientation', 'power_operation_mode',
                  'usb_capability', 'usb_power_delivery_revision', 'usb_typec_revision',
                  'vconn_source', 'preferred_role'):
            tc['port.' + k] = rd('/sys/class/typec/port0/' + k)
        for k in ('accessory_mode', 'supports_usb_power_delivery',
                  'usb_power_delivery_revision', 'number_of_alternate_modes', 'type'):
            tc['partner.' + k] = rd('/sys/class/typec/port0-partner/' + k)
        cable = glob.glob('/sys/class/typec/port0-cable')
        if cable:
            for k in ('type', 'plug_type', 'usb_power_delivery_revision'):
                tc['cable.' + k] = rd(cable[0] + '/' + k)
        d['typec'] = tc
        pdos = []
        for cap in sorted(glob.glob('/sys/class/usb_power_delivery/*/*-capabilities/*')):
            if os.path.isdir(cap):
                vals = ' '.join('%s=%s' % (os.path.basename(f), rd(f))
                                for f in sorted(glob.glob(cap + '/*'))
                                if os.path.isfile(f) and not f.endswith('uevent'))
                pdos.append('%s/%s: %s' % (cap.split('/')[-3], '/'.join(cap.split('/')[-2:]),
                                           vals))
        d['usb.pdos'] = pdos
        u = '/sys/class/udc'
        udc = {}
        for p in glob.glob(u + '/*'):
            n = os.path.basename(p)
            for k in ('state', 'current_speed', 'maximum_speed', 'function',
                      'is_selfpowered', 'a_hnp_support'):
                udc['%s.%s' % (n, k)] = rd(p + '/' + k)
        d['udc'] = udc
        ucsi = glob.glob('/sys/class/power_supply/ucsi-source-psy-*')
        d['ucsi.raw'] = uevent(ucsi[0] + '/uevent') if ucsi else {}
        gad = []
        for g in glob.glob('/sys/kernel/config/usb_gadget/*'):
            fns = [os.path.basename(f) for f in glob.glob(g + '/configs/*/*')
                   if os.path.islink(f)]
            gad.append('%s: udc=%s vid=%s pid=%s functions=%s' % (
                os.path.basename(g), rd(g + '/UDC') or '-', rd(g + '/idVendor'),
                rd(g + '/idProduct'), ','.join(fns)))
        d['usb.gadgets'] = gad

    def _sys(self, d, dt):
        la = (rd('/proc/loadavg', '') or '').split()
        if la:
            d['sys.load1'] = float(la[0])
            d['sys.load5'] = float(la[1])
            d['sys.load15'] = float(la[2])
            d['sys.tasks'] = la[3]
        mi = {}
        for line in (rd('/proc/meminfo', '') or '').splitlines():
            k, _, v = line.partition(':')
            mi[k] = int(v.split()[0]) if v.split() else 0
        d['mem.total_MB'] = mi.get('MemTotal', 0) / 1024
        d['mem.avail_MB'] = mi.get('MemAvailable', 0) / 1024
        d['mem.used_MB'] = d['mem.total_MB'] - d['mem.avail_MB']
        d['mem.cached_MB'] = mi.get('Cached', 0) / 1024
        d['mem.swap_used_MB'] = (mi.get('SwapTotal', 0) - mi.get('SwapFree', 0)) / 1024
        d['mem.shmem_MB'] = mi.get('Shmem', 0) / 1024
        for r in ('cpu', 'memory', 'io'):
            for line in (rd('/proc/pressure/' + r, '') or '').splitlines():
                p = line.split()
                if p:
                    d['psi.%s.%s' % (r, p[0])] = float(p[1].split('=')[1])
        d['sys.uptime'] = float((rd('/proc/uptime', '0') or '0').split()[0])
        d['sys.suspend_ok'] = rd('/sys/power/suspend_stats/success')
        d['sys.suspend_fail'] = rd('/sys/power/suspend_stats/fail')
        d['sys.mem_sleep'] = bracketed(rd('/sys/power/mem_sleep'))
        d['sys.wakeup_count'] = rd('/sys/power/wakeup_count')
        prof, degr = self.pp.get()
        d['sys.profile'] = prof
        d['sys.profile_degraded'] = degr

    def _net(self, d, dt):
        for line in (rd('/proc/net/dev', '') or '').splitlines()[2:]:
            name, _, rest = line.partition(':')
            name = name.strip()
            if name not in ('wlp1s0', 'usb0') and name != self.wifi.iface:
                continue
            f_ = rest.split()
            rx, tx = int(f_[0]), int(f_[8])
            d['net.%s.rx_kBs' % name] = (self._delta('rx.' + name, rx, dt) or 0) / 1e3
            d['net.%s.tx_kBs' % name] = (self._delta('tx.' + name, tx, dt) or 0) / 1e3
            d['net.%s.state' % name] = rd('/sys/class/net/%s/operstate' % name)
        w = dict(self.wifi.info)
        d['wifi.info'] = w
        m = re.match(r'(-?\d+)', w.get('signal', ''))
        d['wifi.dBm'] = int(m.group(1)) if m else None
        for k, key in (('tx bitrate', 'wifi.tx_Mbps'), ('rx bitrate', 'wifi.rx_Mbps')):
            m = re.match(r'([\d.]+) MBit/s', w.get(k, ''))
            d[key] = float(m.group(1)) if m else None

    def _qcom(self, d, dt):
        rp = []
        for r in sorted(glob.glob('/sys/class/remoteproc/*')):
            rp.append((rd(r + '/name'), rd(r + '/state'), rd(r + '/firmware'),
                       rd(r + '/recovery')))
        d['qcom.remoteproc'] = rp
        if not self.root:
            return
        subs = []
        for f in sorted(glob.glob(DBG + '/qcom_stats/*')):
            n = os.path.basename(f)
            if n == 'ddr_stats':
                continue
            txt = rd(f, '') or ''
            m = dict(re.findall(r'^(.+?):\s*(\d+)$', txt, re.M))
            if not m:
                continue
            cnt = int(m.get('Count', 0))
            acc = int(m.get('Accumulated Duration', 0))
            ent = int(m.get('Last Entered At', 0))
            ex = int(m.get('Last Exited At', 0))
            r = self._delta('qs.' + n, acc, dt)
            wk = self._delta('qsc.' + n, cnt, dt)
            asleep = ent > ex
            pct = None if r is None else min(100.0, 100.0 * r / QTIMER_HZ)
            if pct is not None and pct == 0 and asleep:
                pct = 100.0  # accumulated only updates on exit
            subs.append((n, pct, cnt, acc / QTIMER_HZ, asleep, wk))
            d['qs.%s' % n] = pct
        d['qcom.sleep'] = subs
        ddr = []
        txt = rd(DBG + '/qcom_stats/ddr_stats', '') or ''
        rates = []
        for m in re.finditer(r'DDR Freq (\d+)Mhz:.*?count:(\d+)\s+Duration \(ticks\):(\d+)', txt):
            f_, dur = int(m.group(1)), int(m.group(3))
            r = self._delta('ddr.%d' % f_, dur, dt)
            rates.append((f_, r or 0.0, dur))
        tot = sum(r for _, r, _ in rates)
        tot_cum = sum(c for _, _, c in rates) or 1
        for f_, r, cum in rates:
            ddr.append((f_, 100.0 * r / tot if tot else None, 100.0 * cum / tot_cum))
        d['ddr.table'] = ddr
        if tot:
            d['ddr.MHz'] = sum(f_ * r for f_, r, _ in rates) / tot  # residency-weighted
            d['ddr.top_MHz'] = max(rates, key=lambda x: x[1])[0]
        lpm = re.findall(r'DDR LPM Stat Name:(\S+)\s+count:(\d+)\s+Duration \(ticks\):(\d+)', txt)
        d['ddr.lpm'] = lpm

    def _touch(self, d, dt):
        contacts, _, frames, _ = self.inp.snapshot()
        now = time.clock_gettime(time.CLOCK_REALTIME)  # evdev timestamps
        recent = [f for f in frames if f >= now - 1.0]
        iv = [(b - a) * 1000 for a, b in zip(recent, recent[1:])]
        d['touch.contacts'] = len(contacts)
        d['touch.Hz'] = len(recent)
        d['touch.list'] = contacts
        if iv:
            d['touch.iv_mean'] = sum(iv) / len(iv)
            d['touch.iv_min'] = min(iv)
            d['touch.iv_max'] = max(iv)

    def _irq(self, d, dt):
        rows = []
        with open('/proc/interrupts') as f:
            hdr = f.readline().split()
            n = len(hdr)
            for line in f:
                p = line.split()
                if not p:
                    continue
                irq = p[0].rstrip(':')
                cnts = []
                for x in p[1:1 + n]:
                    if x.isdigit():
                        cnts.append(int(x))
                    else:
                        break
                tot = sum(cnts)
                name = ' '.join(p[1 + len(cnts):])
                r = self._delta('irq.' + irq, tot, dt)
                if r:
                    rows.append((irq, name, r, tot))
        rows.sort(key=lambda x: -x[2])
        d['irq.top'] = rows[:16]


class SamplerThread(threading.Thread):
    """Samples off the GTK thread: the battmgr reads are glink round trips to
    the ADSP and take tens of ms."""

    def __init__(self, sampler, app):
        super().__init__(daemon=True)
        self.s, self.app = sampler, app
        self.wake = threading.Event()

    def run(self):
        while True:
            t = time.monotonic()
            if not self.app.paused:
                d = self.s.sample()
                d['sample_ms'] = (time.monotonic() - t) * 1000
                GLib.idle_add(self.app.on_sample, d)
            self.wake.wait(max(0.01, self.app.interval_ms / 1000 - (time.monotonic() - t)))
            self.wake.clear()


# ---------------------------------------------------------------- history

class History:
    def __init__(self, seconds=900):
        self.seconds = seconds
        self.series = collections.defaultdict(collections.deque)

    def push(self, d):
        t = d['t']
        for k, v in d.items():
            if k == 't' or isinstance(v, bool) or not isinstance(v, (int, float)):
                continue
            q = self.series[k]
            q.append((t, float(v)))
            while q and q[0][0] < t - self.seconds:
                q.popleft()

    def get(self, key):
        return self.series.get(key, ())


# ---------------------------------------------------------------- widgets

PALETTE = [(0.95, 0.55, 0.15), (0.30, 0.70, 1.00), (0.45, 0.85, 0.35), (0.95, 0.30, 0.35),
           (0.80, 0.50, 0.95), (0.95, 0.85, 0.25), (0.30, 0.85, 0.80), (0.75, 0.75, 0.75)]
BG = (0.07, 0.07, 0.08)
FG = (0.85, 0.85, 0.85)
DIM = (0.35, 0.35, 0.38)
FONT = 'monospace'


def heat(frac):
    """0 -> green, 0.6 -> yellow, 1 -> red."""
    frac = max(0.0, min(1.0, frac))
    if frac < 0.6:
        return (0.25 + frac, 0.75, 0.3)
    return (0.95, 0.85 - (frac - 0.6) * 1.6, 0.25)


def nice_num(v):
    if v == 0:
        return 1
    e = math.floor(math.log10(abs(v)))
    f = abs(v) / 10 ** e
    for n in (1, 2, 2.5, 5, 10):
        if f <= n:
            return n * 10 ** e
    return 10 * 10 ** e


class StripChart(Gtk.DrawingArea):
    """Rolling time-series plot of history keys."""

    def __init__(self, app, title, series, unit='', ymin=None, ymax=None, height=150,
                 prec=1, scale=1.0, minspan=0):
        super().__init__()
        self.minspan = minspan
        self.app, self.title, self.series, self.unit = app, title, series, unit
        self.ymin, self.ymax, self.prec, self.scale = ymin, ymax, prec, scale
        self.set_content_height(height)
        self.set_hexpand(True)
        self.set_draw_func(self.draw)

    def draw(self, area, cr, w, h):
        cr.set_source_rgb(*BG)
        cr.paint()
        cr.select_font_face(FONT)
        cr.set_font_size(11)
        now = time.monotonic()
        win = self.app.window_s
        t0 = now - win
        data = []
        for i, s in enumerate(self.series):
            key, label = s[0], s[1]
            col = s[2] if len(s) > 2 else PALETTE[i % len(PALETTE)]
            pts = [(t, v * self.scale) for t, v in self.app.hist.get(key) if t >= t0 - 1]
            data.append((label, col, pts))
        vals = [v for _, _, p in data for _, v in p]
        lo = self.ymin if self.ymin is not None else (min(vals) if vals else 0)
        hi = self.ymax if self.ymax is not None else (max(vals) if vals else 1)
        if self.ymax is not None and vals and max(vals) > hi:
            hi = max(vals)
        if self.ymin is not None and vals and min(vals) < lo:
            lo = min(vals)
        if hi - lo < max(self.minspan, 1e-9):
            mid, half = (hi + lo) / 2, max(self.minspan, 2) / 2
            hi, lo = mid + half, mid - half
        step = nice_num((hi - lo) / 4)
        if self.ymin is None:
            lo = math.floor(lo / step) * step
        if self.ymax is None:
            hi = math.ceil(hi / step) * step
        L, R, T, B = 52, 6, 18, 14
        pw, ph = w - L - R, h - T - B
        if pw < 10 or ph < 10:
            return

        def X(t):
            return L + (t - t0) / win * pw

        def Y(v):
            return T + ph - (v - lo) / (hi - lo) * ph
        cr.set_line_width(1)
        cr.set_source_rgb(*DIM)
        v = math.ceil(lo / step) * step
        while v <= hi + 1e-9:
            y = round(Y(v)) + 0.5
            cr.move_to(L, y)
            cr.line_to(L + pw, y)
            cr.stroke()
            txt = '%g' % round(v, 6)
            ext = cr.text_extents(txt)
            cr.move_to(L - 4 - ext.x_advance, y + 4)
            cr.show_text(txt)
            v += step
        nt = 6
        for i in range(nt + 1):
            x = round(L + i * pw / nt) + 0.5
            cr.move_to(x, T)
            cr.line_to(x, T + ph)
            cr.stroke()
            ago = win - i * win / nt
            txt = '-%ds' % ago if ago < 120 else '-%dm' % (ago / 60)
            cr.move_to(min(x + 2, w - 30), h - 2)
            cr.show_text(txt if i < nt else 'now')
        cr.save()
        cr.rectangle(L, T, pw, ph)
        cr.clip()
        cr.set_line_width(1.5)
        for label, col, pts in data:
            if not pts:
                continue
            cr.set_source_rgb(*col)
            first = True
            lastt = None
            for t, v in pts:
                if lastt is not None and t - lastt > max(5, self.app.interval_ms / 250):
                    first = True  # gap (paused)
                if first:
                    cr.move_to(X(t), Y(v))
                    first = False
                else:
                    cr.line_to(X(t), Y(v))
                lastt = t
            cr.stroke()
        cr.restore()
        x = 4
        cr.set_source_rgb(*FG)
        cr.move_to(x, 13)
        txt = self.title + (' [%s]' % self.unit if self.unit else '')
        cr.show_text(txt)
        x += cr.text_extents(txt).x_advance + 14
        for label, col, pts in data:
            cur = ('%.*f' % (self.prec, pts[-1][1])) if pts else '-'
            txt = '%s %s' % (label, cur)
            cr.set_source_rgb(*col)
            cr.rectangle(x, 5, 8, 8)
            cr.fill()
            cr.move_to(x + 11, 13)
            cr.show_text(txt)
            x += cr.text_extents(txt).x_advance + 22


class BarList(Gtk.DrawingArea):
    """Horizontal bars: rows of (label, value, vmax, text, markers=(lo, hi)|None, colour|None)."""

    def __init__(self, label_w=150, row_h=17, text_w=190):
        super().__init__()
        self.rows = []
        self.label_w, self.row_h, self.text_w = label_w, row_h, text_w
        self.set_hexpand(True)
        self.set_draw_func(self.draw)

    def set_rows(self, rows):
        if len(rows) != len(self.rows):
            self.set_content_height(max(1, len(rows)) * self.row_h + 4)
        self.rows = rows
        self.queue_draw()

    def draw(self, area, cr, w, h):
        cr.set_source_rgb(*BG)
        cr.paint()
        cr.select_font_face(FONT)
        cr.set_font_size(11)
        bx = self.label_w
        bw = max(10, w - bx - self.text_w - 8)
        for i, row in enumerate(self.rows):
            label, val, vmax, text = row[:4]
            marks = row[4] if len(row) > 4 else None
            col = row[5] if len(row) > 5 else None
            y = 2 + i * self.row_h
            cr.set_source_rgb(*FG)
            cr.move_to(4, y + 12)
            cr.show_text(str(label)[:int(self.label_w / 7)])
            cr.set_source_rgb(0.16, 0.16, 0.18)
            cr.rectangle(bx, y + 2, bw, self.row_h - 5)
            cr.fill()
            if val is not None and vmax:
                frac = max(0.0, min(1.0, val / vmax))
                cr.set_source_rgb(*(col or heat(frac)))
                cr.rectangle(bx, y + 2, bw * frac, self.row_h - 5)
                cr.fill()
            if marks and vmax:
                cr.set_source_rgb(1, 1, 1)
                cr.set_line_width(2)
                for mk in marks:
                    if mk is None:
                        continue
                    x = bx + bw * max(0.0, min(1.0, mk / vmax))
                    cr.move_to(x, y + 1)
                    cr.line_to(x, y + self.row_h - 2)
                    cr.stroke()
            cr.set_source_rgb(*FG)
            cr.move_to(bx + bw + 8, y + 12)
            cr.show_text(str(text))


class KV(Gtk.Grid):
    """Two-column key/value table with section headers; rows are created lazily."""

    def __init__(self):
        super().__init__(column_spacing=12, row_spacing=1)
        self.add_css_class('kv')
        self.rows = {}
        self.n = 0

    def section(self, title):
        lab = Gtk.Label(label=title, xalign=0)
        lab.add_css_class('section')
        self.attach(lab, 0, self.n, 2, 1)
        self.n += 1

    def set(self, key, value):
        if key not in self.rows:
            k = Gtk.Label(label=key, xalign=0)
            k.add_css_class('key')
            v = Gtk.Label(label='', xalign=0, selectable=False, wrap=True)
            v.set_max_width_chars(70)
            v.add_css_class('val')
            self.attach(k, 0, self.n, 1, 1)
            self.attach(v, 1, self.n, 1, 1)
            self.rows[key] = v
            self.n += 1
        s = str(value) if value is not None else '-'
        lab = self.rows[key]
        if lab.get_label() != s:
            lab.set_label(s)


class TouchCanvas(Gtk.DrawingArea):
    def __init__(self, app):
        super().__init__()
        self.app = app
        self.set_hexpand(True)
        self.set_vexpand(True)
        self.set_content_height(420)
        self.set_draw_func(self.draw)
        self.idle_frames = 0
        self.add_tick_callback(self.tick)

    def tick(self, widget, clock):
        inp = self.app.s.inp
        busy = inp.slots or (inp.frames and
                             time.clock_gettime(time.CLOCK_REALTIME) - inp.frames[-1] < 2)
        if self.get_mapped() and not self.app.paused and (busy or self.idle_frames < 2):
            self.idle_frames = 0 if busy else self.idle_frames + 1
            self.queue_draw()
        return True

    def draw(self, area, cr, w, h):
        cr.set_source_rgb(*BG)
        cr.paint()
        inp = self.app.s.inp
        info = inp.touch_info()
        cr.select_font_face(FONT)
        cr.set_font_size(11)
        if not info:
            cr.set_source_rgb(*FG)
            cr.move_to(10, 20)
            cr.show_text('no multitouch evdev device readable: %s' % '; '.join(inp.errors))
            return
        ax = info['abs'].get(ABS_MT_POSITION_X, {'min': 0, 'max': 1})
        ay = info['abs'].get(ABS_MT_POSITION_Y, {'min': 0, 'max': 1})
        rx, ry = ax['max'] - ax['min'] or 1, ay['max'] - ay['min'] or 1
        sc = min((w - 20) / rx, (h - 30) / ry)
        ox, oy = (w - rx * sc) / 2, 20

        def P(x, y):
            return ox + (x - ax['min']) * sc, oy + (y - ay['min']) * sc
        cr.set_source_rgb(0.12, 0.12, 0.14)
        cr.rectangle(ox, oy, rx * sc, ry * sc)
        cr.fill()
        cr.set_source_rgb(*DIM)
        cr.set_line_width(1)
        for i in range(1, 8):
            cr.move_to(ox + rx * sc * i / 8, oy)
            cr.line_to(ox + rx * sc * i / 8, oy + ry * sc)
            cr.move_to(ox, oy + ry * sc * i / 8)
            cr.line_to(ox + rx * sc, oy + ry * sc * i / 8)
        cr.stroke()
        cr.set_source_rgb(*FG)
        cr.move_to(ox, 14)
        cr.show_text('raw panel coordinates  x %d..%d  y %d..%d  (origin top-left)' % (
            ax['min'], ax['max'], ay['min'], ay['max']))
        contacts, trails, frames, _ = inp.snapshot()
        now = time.monotonic()
        cr.set_line_width(2)
        for tid, tr in trails.items():
            col = PALETTE[tid % len(PALETTE)]
            for (t1, x1, y1), (t2, x2, y2) in zip(tr, tr[1:]):
                a = max(0.0, 1 - (now - t2) / 1.5)
                cr.set_source_rgba(*col, a)
                cr.move_to(*P(x1, y1))
                cr.line_to(*P(x2, y2))
                cr.stroke()
                cr.set_source_rgba(*col, a)
                cr.arc(*P(x2, y2), 1.5, 0, 2 * math.pi)
                cr.fill()
        for c in contacts:
            if ABS_MT_POSITION_X not in c:
                continue
            col = PALETTE[c['id'] % len(PALETTE)]
            x, y = P(c[ABS_MT_POSITION_X], c[ABS_MT_POSITION_Y])
            r = max(6, c.get(ABS_MT_TOUCH_MAJOR, 0) * sc / 2) if c.get(ABS_MT_TOUCH_MAJOR) else 14
            cr.set_source_rgba(*col, 0.35)
            cr.arc(x, y, r, 0, 2 * math.pi)
            cr.fill()
            cr.set_source_rgb(*col)
            cr.arc(x, y, r, 0, 2 * math.pi)
            cr.stroke()
            cr.move_to(x - 14, y)
            cr.line_to(x + 14, y)
            cr.move_to(x, y - 14)
            cr.line_to(x, y + 14)
            cr.stroke()
            cr.move_to(x + r + 4, y - 4)
            cr.show_text('s%d id%d (%d,%d)' % (c['slot'], c['id'], c[ABS_MT_POSITION_X],
                                              c[ABS_MT_POSITION_Y]))


# ---------------------------------------------------------------- app

CSS = b'''
.kv label { font-family: monospace; font-size: 10pt; }
.kv .key { color: #9aa; }
.kv .section { font-weight: bold; color: #fa3; margin-top: 6px; }
.mono { font-family: monospace; font-size: 10pt; }
.hdr { font-family: monospace; font-size: 10pt; }
textview.mono { font-size: 9pt; }
'''


def scrolled(child):
    sw = Gtk.ScrolledWindow()
    sw.set_child(child)
    sw.set_vexpand(True)
    sw.set_hexpand(True)
    return sw


def vbox(*children, spacing=4):
    b = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=spacing)
    for c in children:
        b.append(c)
    return b


def hbox(*children, spacing=8):
    b = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=spacing)
    for c in children:
        b.append(c)
    return b


def framed(title, child):
    f = Gtk.Frame(label=title)
    f.set_child(child)
    return f


class Monitor(Gtk.Application):
    def __init__(self, args):
        super().__init__(application_id='org.caihong.Monitor',
                         flags=Gio.ApplicationFlags.NON_UNIQUE)
        self.args = args
        self.interval_ms = args.interval
        self.window_s = 120
        self.paused = False
        self.hist = History()
        self.last = {}
        self.csv = None
        self.csv_keys = None
        self.charts = []

    # ---- construction

    def do_activate(self):
        self.s = Sampler()
        prov = Gtk.CssProvider()
        if hasattr(prov, 'load_from_string'):
            prov.load_from_string(CSS.decode())
        else:
            prov.load_from_data(CSS, -1)
        Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(), prov,
                                                  Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        win = Gtk.ApplicationWindow(application=self, title='caihong-monitor')
        win.set_default_size(1500, 1000)
        self.nb = Gtk.Notebook()
        self.nb.set_scrollable(True)
        self.pages = {}
        for name, build in (('Overview', self.build_overview), ('Power', self.build_power),
                            ('CPU/GPU/DDR', self.build_perf), ('Thermal', self.build_thermal),
                            ('Display', self.build_display), ('Touch/Input', self.build_touch),
                            ('USB', self.build_usb), ('Qualcomm', self.build_qcom),
                            ('Net', self.build_net), ('System', self.build_system),
                            ('Raw', self.build_raw)):
            w, upd = build()
            self.pages[name] = upd
            self.nb.append_page(w, Gtk.Label(label=name))
        root = vbox(self.build_toolbar(), self.nb, spacing=0)
        win.set_child(root)
        win.present()
        if self.args.log:
            self.start_csv(self.args.log)
        self.thread = SamplerThread(self.s, self)
        self.thread.start()
        if self.args.screenshot:
            self.shot_page = 0
            GLib.timeout_add(4000, self.screenshot_step, win)

    def screenshot_step(self, win):
        """--screenshot DIR: save every tab as PNG, then quit (for headless checks)."""
        w, h = win.get_width(), win.get_height()
        snap = Gtk.Snapshot()
        Gtk.WidgetPaintable.new(win).snapshot(snap, w, h)
        node = snap.to_node()
        if node:
            tex = win.get_native().get_renderer().render_texture(node, None)
            name = self.nb.get_tab_label_text(self.nb.get_nth_page(self.shot_page))
            tex.save_to_png(os.path.join(self.args.screenshot, '%02d-%s.png' % (
                self.shot_page, re.sub(r'\W', '_', name))))
        self.shot_page += 1
        if self.shot_page >= self.nb.get_n_pages():
            self.quit()
            return False
        self.nb.set_current_page(self.shot_page)
        return True

    def chart(self, *a, **kw):
        c = StripChart(self, *a, **kw)
        self.charts.append(c)
        return c

    def build_toolbar(self):
        self.pause_btn = Gtk.ToggleButton(label='Pause')
        self.pause_btn.connect('toggled', lambda b: setattr(self, 'paused', b.get_active()))
        ivals = [250, 500, 1000, 2000, 5000]
        iv = Gtk.DropDown.new_from_strings(['%d ms' % v for v in ivals])
        iv.set_selected(ivals.index(self.interval_ms) if self.interval_ms in ivals else 2)
        if self.interval_ms not in ivals:
            self.interval_ms = 1000

        def on_iv(dd, _):
            self.interval_ms = ivals[dd.get_selected()]
            self.reschedule()
        iv.connect('notify::selected', on_iv)
        wins = [30, 120, 300, 900]
        wd = Gtk.DropDown.new_from_strings(['%ds' % v if v < 120 else '%dm' % (v // 60)
                                            for v in wins])
        wd.set_selected(1)

        def on_wd(dd, _):
            self.window_s = wins[dd.get_selected()]
            for c in self.charts:
                c.queue_draw()
        wd.connect('notify::selected', on_wd)
        self.csv_btn = Gtk.ToggleButton(label='CSV log')
        self.csv_btn.connect('toggled', self.on_csv)
        self.status = Gtk.Label(xalign=0)
        self.status.add_css_class('hdr')
        self.status.set_hexpand(True)
        bar = hbox(self.pause_btn, Gtk.Label(label='interval'), iv, Gtk.Label(label='window'),
                   wd, self.csv_btn, self.status)
        bar.set_margin_start(6)
        bar.set_margin_end(6)
        bar.set_margin_top(4)
        bar.set_margin_bottom(4)
        return bar

    def reschedule(self):
        if getattr(self, 'thread', None):
            self.thread.wake.set()

    def on_csv(self, btn):
        if btn.get_active():
            if not self.csv:
                home = os.path.expanduser('~')
                if os.environ.get('SUDO_USER'):  # write next to the invoking user's files
                    home = os.path.expanduser('~' + os.environ['SUDO_USER'])
                path = os.path.join(home, time.strftime('caihong-monitor-%Y%m%d-%H%M%S.csv'))
                self.start_csv(path)
        elif self.csv:
            self.csv.close()
            self.csv = None

    def start_csv(self, path):
        try:
            self.csv = open(path, 'w', buffering=1)
            if os.environ.get('SUDO_UID'):
                os.chown(path, int(os.environ['SUDO_UID']), int(os.environ['SUDO_GID']))
            self.csv_path = path
            self.csv_keys = None
            if not self.csv_btn.get_active():
                self.csv_btn.set_active(True)
        except OSError as e:
            self.csv = None
            self.status.set_label('CSV: %s' % e)

    def write_csv(self, d):
        nums = {k: v for k, v in d.items()
                if isinstance(v, (int, float)) and not isinstance(v, bool)}
        if self.csv_keys is None:
            if 'util.cpu' not in nums:
                return  # first sample: rates not known yet, so the header would miss them
            extra = {'vbl.Hz', 'vbl.ms', 'vbl.min', 'vbl.max', 'vbl.sd', 'touch.iv_mean',
                     'touch.iv_min', 'touch.iv_max'}
            self.csv_keys = ['wall'] + sorted(set(nums) | extra)
            self.csv.write(','.join(self.csv_keys) + '\n')
        row = [time.strftime('%Y-%m-%dT%H:%M:%S')] + [
            '' if nums.get(k) is None else ('%.6g' % nums[k]) for k in self.csv_keys[1:]]
        self.csv.write(','.join(row) + '\n')

    # ---- tick

    def on_sample(self, d):
        if True:
            self.last = d
            self.hist.push(d)
            if self.csv:
                self.write_csv(d)
            for name, upd in self.pages.items():
                try:
                    upd(d)
                except Exception as e:
                    print('update %s: %r' % (name, e))
            for c in self.charts:
                if c.get_mapped():
                    c.queue_draw()
            errs = [k for k in d if k.startswith('err.')]
            self.status.set_label('%s  up %s  %s  sample %.0f ms%s%s' % (
                time.strftime('%H:%M:%S'), fmt_hms(d.get('sys.uptime')),
                'root (debugfs on)' if self.s.root else 'user (debugfs off: run as root)',
                d['sample_ms'],
                ('  CSV ' + self.csv_path) if self.csv else '',
                ('  errors: ' + ','.join(e[4:] for e in errs)) if errs else ''))
            for e in errs:
                print(e, d[e])
        return False

    # ---- pages. Each build_* returns (widget, update(d)).

    def build_overview(self):
        kv = KV()
        charts = [
            self.chart('Power', [('usb.W', 'USB in'), ('bat.W', 'battery'), ('sys.W', 'system')],
                       'W', prec=2),
            self.chart('CPU clusters', [('cpu.policy0.MHz', 'p0 A520'), ('cpu.policy2.MHz', 'p2 A720'),
                                        ('cpu.policy5.MHz', 'p5 A720'), ('cpu.policy7.MHz', 'p7 X4'),
                                        ('gpu.MHz', 'GPU')], 'MHz', ymin=0, prec=0),
            self.chart('Load', [('util.cpu', 'CPU all'), ('util.policy7', 'X4'),
                                ('gpu.busy', 'GPU busy')], '%', ymin=0, ymax=100, prec=0),
            self.chart('Temperature', [('temp.cpu', 'CPU'), ('temp.gpu', 'GPU'), ('temp.ddr', 'DDR'),
                                       ('bat.temp', 'battery'), ('temp.pmic', 'PMIC')],
                       '°C', prec=1, minspan=5),
            self.chart('Display', [('disp.Hz', 'mode Hz'), ('vbl.Hz', 'vblank Hz'),
                                   ('disp.commit_fps', 'commits/s'), ('bl.pct', 'backl %')],
                       '', ymin=0, prec=1),
        ]
        w = hbox(scrolled(kv), vbox(*charts), spacing=8)
        kv.set_size_request(430, -1)
        w.get_first_child().set_hexpand(False)
        w.get_first_child().set_size_request(440, -1)

        def upd(d):
            kv.section('Battery') if not kv.rows else None
            kv.set('state', '%s / %s' % (d.get('bat.status'), d.get('bat.charge_type')))
            kv.set('level', '%s %%  %s Wh' % (fmt(d.get('bat.pct'), prec=0), fmt(d.get('bat.Wh'))))
            kv.set('battery', '%s V  %s mA  %s W' % (fmt(d.get('bat.V'), prec=3),
                                                      fmt(d.get('bat.mA'), prec=0), fmt(d.get('bat.W'))))
            kv.set('USB in', '%s V  %s mA  %s W  (%s)' % (
                fmt(d.get('usb.V'), prec=2), fmt(d.get('usb.mA'), prec=0), fmt(d.get('usb.W')),
                d.get('usb.type') if d.get('usb.online') else 'offline'))
            kv.set('system ≈ in − bat', fmt(d.get('sys.W'), 'W'))
            kv.set('TTF / TTE (fw)', '%s / %s' % (fmt_hms(d.get('bat.ttf')), fmt_hms(d.get('bat.tte'))))
            if 'cpu' not in kv.rows:
                kv.section('Performance')
            for p in d.get('cpu.policies', []):
                kv.set(p['name'], 'cpu%s  %4d MHz  %s' % (p['cpus'].replace(' ', ','),
                                                          (p['cur'] or 0) // 1000, p['gov']))
            kv.set('cpu', 'util %s %%  load %s' % (fmt(d.get('util.cpu'), prec=0), d.get('sys.load1')))
            kv.set('gpu', '%s MHz  busy %s %%' % (fmt(d.get('gpu.MHz'), prec=0),
                                                  fmt(d.get('gpu.busy'), prec=0)))
            kv.set('ddr', '%s MHz (residency-weighted)' % fmt(d.get('ddr.MHz'), prec=0)
                   if d.get('ddr.MHz') else ('root needed' if not self.s.root else '-'))
            kv.set('profile', '%s%s' % (d.get('sys.profile'),
                                        ' (degraded: %s)' % d['sys.profile_degraded']
                                        if d.get('sys.profile_degraded') else ''))
            kv.set('hottest', '%s °C' % fmt(d.get('temp.max'), prec=1))
            if 'mode' not in kv.rows:
                kv.section('Display / IO')
            m = d.get('disp.mode')
            kv.set('mode', '%s @ %s Hz  vtotal %s' % (m.name.decode() if m else '-',
                                                      fmt(d.get('disp.Hz'), prec=3),
                                                      d.get('disp.vtotal')))
            kv.set('backlight', '%s / %s (%s %%)' % (d.get('bl.actual'), d.get('bl.max'),
                                                    fmt(d.get('bl.pct'), prec=0)))
            tc = d.get('typec', {})
            kv.set('type-c', '%s/%s %s' % (bracketed(tc.get('port.data_role')),
                                           bracketed(tc.get('port.power_role')),
                                           tc.get('port.power_operation_mode')))
            wi = d.get('wifi.info', {})
            kv.set('wifi', '%s  %s dBm  tx %s' % (wi.get('SSID', wi.get('state', '-')),
                                                  d.get('wifi.dBm'), wi.get('tx bitrate', '-')))
            kv.set('mem', '%s / %s MB' % (fmt(d.get('mem.used_MB'), prec=0),
                                          fmt(d.get('mem.total_MB'), prec=0)))
        return w, upd

    def build_power(self):
        kv = KV()
        raw = KV()
        charts = vbox(
            self.chart('Power', [('usb.W', 'USB in'), ('bat.W', 'battery (+chg)'),
                                 ('sys.W', 'system')], 'W', prec=3),
            self.chart('Current', [('bat.mA', 'battery'), ('usb.mA', 'USB in'),
                                   ('usb.mA_limit', 'input limit')], 'mA', prec=0),
            self.chart('Battery voltage', [('bat.V', 'V'), ('bat.Vocv', 'OCV')], 'V', prec=3,
                       minspan=0.05),
            self.chart('USB voltage', [('usb.V', 'VBUS')], 'V', prec=2, minspan=0.5),
            self.chart('Capacity / temp', [('bat.pct', '%'), ('bat.temp', '°C')], '', prec=1))
        w = hbox(scrolled(vbox(kv, raw)), charts)
        w.get_first_child().set_size_request(520, -1)
        w.get_first_child().set_hexpand(False)

        def upd(d):
            if not kv.rows:
                kv.section('Battery (qcom-battmgr-bat, derived)')
            kv.set('status', d.get('bat.status'))
            kv.set('charge type', d.get('bat.charge_type'))
            kv.set('capacity', fmt(d.get('bat.pct'), '%', 0))
            kv.set('voltage', fmt(d.get('bat.V'), 'V', 4))
            kv.set('OCV', fmt(d.get('bat.Vocv'), 'V', 4))
            kv.set('V − OCV', fmt((d['bat.V'] - d['bat.Vocv']) * 1e3
                                  if d.get('bat.V') and d.get('bat.Vocv') else None, 'mV', 1))
            kv.set('current', fmt(d.get('bat.mA'), 'mA', 1))
            kv.set('power', fmt(d.get('bat.W'), 'W', 3))
            kv.set('C-rate', fmt(d.get('bat.C'), 'C', 3))
            kv.set('charge', '%s / %s mAh (design %s)' % (fmt(d.get('bat.mAh'), prec=0),
                                                          fmt(d.get('bat.mAh_full'), prec=0),
                                                          fmt(d.get('bat.mAh_design'), prec=0)))
            kv.set('energy (charge×OCV)', fmt(d.get('bat.Wh'), 'Wh', 2))
            kv.set('internal R', fmt(d.get('bat.Rint_mohm'), 'mΩ', 1))
            kv.set('I²R loss', fmt((d['bat.mA'] / 1e3) ** 2 * d['bat.Rint_mohm']
                                   if d.get('bat.mA') is not None and d.get('bat.Rint_mohm')
                                   else None, 'mW', 1))
            kv.set('temp', fmt(d.get('bat.temp'), '°C', 1))
            kv.set('SoH / cycles', '%s %% / %s' % (d.get('bat.soh'), d.get('bat.cycles')))
            kv.set('TTF (fw)', fmt_hms(d.get('bat.ttf')))
            kv.set('TTE (fw)', fmt_hms(d.get('bat.tte')))
            kv.set('TTE (charge / −I)', fmt_hms(d['bat.mAh'] / -d['bat.mA'] * 3600)
                   if d.get('bat.mA') and d['bat.mA'] < 0 and d.get('bat.mAh') else '-')
            if 'online' not in kv.rows:
                kv.section('Input (qcom-battmgr-usb / wls)')
            kv.set('online', '%s  type %s' % (d.get('usb.online'), d.get('usb.type')))
            kv.set('VBUS', '%s V (max %s)' % (fmt(d.get('usb.V'), prec=3), fmt(d.get('usb.Vmax'), prec=1)))
            kv.set('input current', '%s mA (max %s, limit %s)' % (
                fmt(d.get('usb.mA'), prec=0), fmt(d.get('usb.mA_max'), prec=0),
                fmt(d.get('usb.mA_limit'), prec=0)))
            kv.set('input power', fmt(d.get('usb.W'), 'W', 3))
            kv.set('system ≈ in − bat', fmt(d.get('sys.W'), 'W', 3))
            kv.set('efficiency bat/in', fmt(100 * d['bat.W'] / d['usb.W']
                                            if d.get('usb.W') and d.get('bat.W') is not None else None,
                                            '%', 0))
            kv.set('wireless online', d.get('wls.online'))
            if not raw.rows:
                raw.section('Raw uevents')
            for src in ('bat.raw', 'usb.raw', 'ucsi.raw'):
                for k, v in d.get(src, {}).items():
                    if k.startswith('POWER_SUPPLY_') and k != 'POWER_SUPPLY_NAME':
                        raw.set('%s %s' % (src[:-4], k[13:].lower()), v)
        return w, upd

    def build_perf(self):
        freq = BarList(label_w=170, text_w=260)
        util = BarList(label_w=110, text_w=120)
        idle = BarList(label_w=170, text_w=120)
        gpu = BarList(label_w=170, text_w=260)
        ddr = BarList(label_w=110, text_w=200)
        clients = Gtk.Label(xalign=0, yalign=0)
        clients.add_css_class('mono')
        kv = KV()
        left = vbox(framed('cpufreq (bar = cur / hw max; white = scaling min/max)', freq),
                    framed('utilisation (/proc/stat)', util),
                    framed('cpuidle residency', idle),
                    framed('GPU / UFS devfreq', gpu),
                    framed('GPU clients (DRM fdinfo, drm-engine-gpu)', clients),
                    framed('DDR frequency residency over last interval (bar) / since boot',
                           ddr), kv)
        charts = vbox(
            self.chart('CPU freq', [('cpu.policy0.MHz', 'p0'), ('cpu.policy2.MHz', 'p2'),
                                    ('cpu.policy5.MHz', 'p5'), ('cpu.policy7.MHz', 'p7')],
                       'MHz', ymin=0, prec=0),
            self.chart('Utilisation', [('util.policy0', 'p0'), ('util.policy2', 'p2'),
                                       ('util.policy5', 'p5'), ('util.policy7', 'p7'),
                                       ('gpu.busy', 'GPU')], '%', ymin=0, ymax=100, prec=0),
            self.chart('GPU', [('gpu.MHz', 'MHz')], 'MHz', ymin=0, prec=0),
            self.chart('DDR', [('ddr.MHz', 'weighted'), ('ddr.top_MHz', 'top')], 'MHz',
                       ymin=0, prec=0),
            self.chart('Freq transitions', [('cpu.policy0.trans_s', 'p0'), ('cpu.policy2.trans_s', 'p2'),
                                            ('cpu.policy5.trans_s', 'p5'),
                                            ('cpu.policy7.trans_s', 'p7')], '/s', ymin=0, prec=0))
        w = hbox(scrolled(left), charts)

        def upd(d):
            rows = []
            for p in d.get('cpu.policies', []):
                hw = p['hwmax'] or 1
                rows.append(('%s cpu%s' % (p['name'], p['cpus'].replace(' ', ',')),
                             p['cur'], hw,
                             '%4d MHz hw %s avg %s %s' % ((p['cur'] or 0) // 1000,
                                                          (p['hw'] or 0) // 1000,
                                                          (p['avg'] or 0) // 1000 if p['avg'] else '-',
                                                          p['gov']),
                             (p['min'], p['max'])))
            freq.set_rows(rows)
            urows = [('all', d.get('util.cpu'), 100, '%s %%' % fmt(d.get('util.cpu'), prec=1))]
            for c in range(self.s.ncpu):
                u = d.get('util.cpu%d' % c)
                urows.append(('cpu%d%s' % (c, '' if d.get('cpu%d.online' % c) == '1' else ' off'),
                              u, 100, '%s %%' % fmt(u, prec=1)))
            util.set_rows(urows)
            irows = []
            for c in range(self.s.ncpu):
                for st in ('state0', 'state1', 'state2'):
                    v = d.get('idle.%d.%s' % (c, st))
                    if 'idle.%d.%s' % (c, st) in d:
                        irows.append(('cpu%d %s' % (c, d.get('idle.name.' + st, st)), v, 100,
                                      '%s %%' % fmt(v, prec=1), None, (0.3, 0.6, 1.0)))
            idle.set_rows(irows)
            gpu.set_rows([
                ('GPU %s' % d.get('gpu.gov'), d.get('gpu.MHz'), d.get('gpu.opps', [1])[-1] or 1,
                 '%s MHz target %s' % (fmt(d.get('gpu.MHz'), prec=0), fmt(d.get('gpu.target_MHz'), prec=0)),
                 (d.get('gpu.min_MHz'), d.get('gpu.max_MHz'))),
                ('GPU busy', d.get('gpu.busy'), 100, '%s %%' % fmt(d.get('gpu.busy'), prec=1)),
                ('UFS', d.get('ufs.MHz'), 403, '%s MHz' % fmt(d.get('ufs.MHz'), prec=1))])
            clients.set_label('\n'.join('%-18s id %-4s %5.1f %%  %s' % c
                                        for c in d.get('gpu.clients', [])[:8]) or '(no GPU clients)')
            if self.s.root:
                ddr.set_rows([('%d MHz' % f_, r, 100,
                               '%s %%  boot %4.1f %%' % (fmt(r, prec=1), cum), None,
                               (0.95, 0.55, 0.15))
                              for f_, r, cum in d.get('ddr.table', [])])
            else:
                ddr.set_rows([('root needed', None, 1, 'debugfs qcom_stats/ddr_stats')])
            if not kv.rows:
                kv.section('Scheduler / governors')
            kv.set('cpufreq driver', ', '.join(sorted({p['driver'] or '?'
                                                        for p in d.get('cpu.policies', [])})))
            kv.set('power profile', d.get('sys.profile'))
            kv.set('load avg', '%s %s %s  tasks %s' % (d.get('sys.load1'), d.get('sys.load5'),
                                                       d.get('sys.load15'), d.get('sys.tasks')))
            kv.set('ctx switches', fmt(d.get('sys.ctxt_s'), '/s', 0))
            kv.set('interrupts', fmt(d.get('sys.intr_s'), '/s', 0))
            kv.set('PSI cpu some', '%s %% (avg10)' % d.get('psi.cpu.some'))
            kv.set('PSI mem some/full', '%s / %s %%' % (d.get('psi.memory.some'), d.get('psi.memory.full')))
            kv.set('PSI io some/full', '%s / %s %%' % (d.get('psi.io.some'), d.get('psi.io.full')))
            kv.set('DDR LPM', '  '.join('%s:%s' % (n, c) for n, c, _ in d.get('ddr.lpm', [])) or '-')
        return w, upd

    def build_thermal(self):
        bars = BarList(label_w=230, text_w=90, row_h=15)
        cool = BarList(label_w=260, text_w=90)
        chart = vbox(
            self.chart('Group maxima', [('temp.cpu', 'CPU'), ('temp.cpuss', 'CPUSS'),
                                        ('temp.gpu', 'GPU'), ('temp.ddr', 'DDR'),
                                        ('temp.nsp', 'NSP'), ('temp.modem', 'modem')],
                       '°C', prec=1, height=220, minspan=5),
            self.chart('Other', [('bat.temp', 'battery'), ('temp.pmic', 'PMIC'),
                                 ('temp.wifi', 'wifi')], '°C', prec=1, height=180, minspan=5),
            framed('cooling devices (cur_state / max_state)', cool))
        w = hbox(scrolled(framed('thermal zones (0–100 °C)', bars)), chart)
        w.get_first_child().set_size_request(560, -1)
        w.get_first_child().set_hexpand(False)

        def upd(d):
            bars.set_rows([(n, v, 100, '%.1f °C' % v) for n, v in d.get('thermal.zones', [])])
            cool.set_rows([(t, c, m or 1, '%s / %s' % (c, m), None,
                            (0.95, 0.3, 0.35) if c else None)
                           for t, c, m in d.get('thermal.cooling', [])])
        return w, upd

    def build_display(self):
        kv = KV()
        modes = Gtk.Label(xalign=0, yalign=0)
        modes.add_css_class('mono')
        vbl_btn = Gtk.CheckButton(label='measure vblank timing (keeps the vblank irq on)')
        vbl_btn.connect('toggled', lambda b: self.s.vbl.enabled.set() if b.get_active()
                        else self.s.vbl.enabled.clear())
        charts = vbox(
            self.chart('Refresh', [('disp.Hz', 'mode'), ('vbl.Hz', 'measured')], 'Hz', ymin=0,
                       prec=2),
            self.chart('Vblank interval', [('vbl.ms', 'mean'), ('vbl.min', 'min'), ('vbl.max', 'max')],
                       'ms', prec=2),
            self.chart('Commits (msm vblank fps)', [('disp.commit_fps', 'fps')], '/s', ymin=0, prec=0),
            self.chart('Backlight', [('bl.actual', 'actual')], 'raw', ymin=0, prec=0),
            self.chart('DPU core clock', [('disp.core_clk_MHz', 'core')], 'MHz', ymin=0, prec=0))
        w = hbox(scrolled(vbox(vbl_btn, kv, framed('connector modes', modes))), charts)
        w.get_first_child().set_size_request(640, -1)
        w.get_first_child().set_hexpand(False)
        ml = []
        for m in self.s.drm.modes:
            ml.append('%-9s %8.3f Hz  clk %d  htot %d  vtot %5d  vfp %4d  vbp %d%s' % (
                m.name.decode(), m.hz() or 0, m.clock, m.htotal, m.vtotal,
                m.vsync_start - m.vdisplay, m.vtotal - m.vsync_end,
                '  pref' if m.type & 0x8 else ''))
        modes.set_label('\n'.join(ml) or '(none)')

        def upd(d):
            m = d.get('disp.mode')
            if not kv.rows:
                kv.section('Active mode (DRM GETCRTC on %s)' % self.s.drm.card)
            if m:
                kv.set('crtc / fb', '%s (index %s) / fb %s' % (d.get('disp.crtc'),
                                                              d.get('disp.crtc_index'), d.get('disp.fb')))
                kv.set('name', m.name.decode())
                kv.set('refresh', '%.4f Hz (vrefresh field %d)' % (m.hz() or 0, m.vrefresh))
                kv.set('pixel clock', '%.3f MHz' % (m.clock / 1e3))
                kv.set('horizontal', 'act %d fp %d sync %d bp %d total %d' % (
                    m.hdisplay, m.hsync_start - m.hdisplay, m.hsync_end - m.hsync_start,
                    m.htotal - m.hsync_end, m.htotal))
                kv.set('vertical', 'act %d fp %d sync %d bp %d total %d' % (
                    m.vdisplay, m.vsync_start - m.vdisplay, m.vsync_end - m.vsync_start,
                    m.vtotal - m.vsync_end, m.vtotal))
                kv.set('line time', '%.3f µs' % (m.htotal / m.clock * 1e3))
                kv.set('frame time', '%.3f ms' % (1e3 / m.hz()) if m.hz() else '-')
                kv.set('flags / type', '0x%x / 0x%x' % (m.flags, m.type))
            kv.set('panel size', '%d × %d mm' % self.s.drm.mm)
            kv.set('connector', '%s, %s, dpms %s' % (d.get('disp.status'), d.get('disp.enabled'),
                                                    d.get('disp.dpms')))
            kv.set('msm.dpu_seamless_vfp', d.get('disp.seamless_vfp'))
            if 'measured' not in kv.rows:
                kv.section('Vblank (DRM_IOCTL_WAIT_VBLANK)')
            if 'vbl.Hz' in d:
                kv.set('measured', '%.3f Hz  mean %.3f ms  min %.3f  max %.3f  σ %.3f ms' % (
                    d['vbl.Hz'] or 0, d['vbl.ms'], d['vbl.min'], d['vbl.max'], d['vbl.sd']))
            else:
                kv.set('measured', 'off' + (' (%s)' % self.s.vbl.error if self.s.vbl.error else ''))
            if 'raw' not in kv.rows:
                kv.section('Backlight (%s)' % d.get('bl.name'))
            kv.set('raw', '%s (actual %s) / %s' % (d.get('bl.raw'), d.get('bl.actual'), d.get('bl.max')))
            kv.set('percent', fmt(d.get('bl.pct'), '%', 1))
            kv.set('bl_power / scale', '%s / %s' % (d.get('bl.power'), d.get('bl.scale')))
            if 'commits' not in kv.rows:
                kv.section('DPU (debugfs)')
            if self.s.root:
                kv.set('commits', '%s /s  total frames %s' % (d.get('disp.commit_fps'),
                                                             d.get('disp.framecount')))
                kv.set('core clock', fmt(d.get('disp.core_clk_MHz'), 'MHz', 0))
                kv.set('vrr_range', d.get('disp.vrr_range'))
                kv.set('planes', '\n'.join(d.get('disp.planes', [])) or '-')
            else:
                kv.set('commits', 'root needed')
        return w, upd

    def build_touch(self):
        canvas = TouchCanvas(self)
        kv = KV()
        log = Gtk.Label(xalign=0, yalign=0)
        log.add_css_class('mono')
        devs = Gtk.Label(xalign=0, yalign=0)
        devs.add_css_class('mono')
        lines = []
        for fd, info in self.s.inp.devs.items():
            lines.append('%s  %s%s' % (info['path'], info['name'],
                                       '  [touch]' if fd == self.s.inp.touch_fd else ''))
            for c, a in info['abs'].items():
                lines.append('    %-16s min %6d max %6d fuzz %d res %d' % (
                    ABS_NAMES.get(c, 'ABS_%#x' % c), a['min'], a['max'], a['fuzz'], a['res']))
            keys = [KEY_NAMES.get(k, str(k)) for k in sorted(info['keys'])]
            if keys:
                lines.append('    keys: ' + ' '.join(keys))
            if info['sw']:
                lines.append('    switches: ' + ' '.join(SW_NAMES.get(s, str(s)) for s in info['sw']))
        lines += self.s.inp.errors
        devs.set_label('\n'.join(lines))
        chart = self.chart('Touch report rate', [('touch.Hz', 'frames/s'),
                                                 ('touch.contacts', 'contacts')], '', ymin=0, prec=0,
                           minspan=10)
        side = vbox(kv, framed('input devices', devs), framed('key / switch events', log))
        side.set_size_request(520, -1)
        w = hbox(vbox(canvas, chart), scrolled(side))
        w.get_last_child().set_hexpand(False)
        w.get_last_child().set_size_request(540, -1)

        def upd(d):
            lg = list(self.s.inp.log)
            contacts = d.get('touch.list', [])
            now = time.time()
            if not kv.rows:
                kv.section('Multitouch')
            kv.set('contacts', '%d (max seen %d)' % (len(contacts), self.s.inp.max_contacts))
            kv.set('report rate', '%d frames/s' % d.get('touch.Hz', 0))
            kv.set('frame interval', 'mean %.2f  min %.2f  max %.2f ms' % (
                d['touch.iv_mean'], d['touch.iv_min'], d['touch.iv_max'])
                if 'touch.iv_mean' in d else '-')
            kv.set('frames total', self.s.inp.frame_total)
            kv.set('SYN_DROPPED', self.s.inp.dropped)
            for i in range(10):
                key = 'slot %d' % i
                c = next((c for c in contacts if c['slot'] == i), None)
                if c:
                    kv.set(key, 'id %d  x %s y %s  major %s minor %s  p %s  frames %d  %.1fs' % (
                        c['id'], c.get(ABS_MT_POSITION_X), c.get(ABS_MT_POSITION_Y),
                        c.get(ABS_MT_TOUCH_MAJOR), c.get(ABS_MT_TOUCH_MINOR),
                        c.get(ABS_MT_PRESSURE), c.get('n', 0), now - c.get('t0', now)))
                elif key in kv.rows:
                    kv.set(key, '-')
            log.set_label('\n'.join(reversed(lg[-30:])) or '(press a key / power button)')
        return w, upd

    def build_usb(self):
        kv = KV()
        charts = vbox(
            self.chart('VBUS', [('usb.V', 'V')], 'V', prec=3, minspan=0.5),
            self.chart('Input current', [('usb.mA', 'now'), ('usb.mA_limit', 'limit'),
                                         ('usb.mA_max', 'max')], 'mA', ymin=0, prec=0),
            self.chart('Input power', [('usb.W', 'W')], 'W', ymin=0, prec=2),
            self.chart('usb0 traffic', [('net.usb0.rx_kBs', 'rx'), ('net.usb0.tx_kBs', 'tx')],
                       'kB/s', ymin=0, prec=1))
        w = hbox(scrolled(kv), charts)
        w.get_first_child().set_size_request(560, -1)
        w.get_first_child().set_hexpand(False)

        def upd(d):
            if not kv.rows:
                kv.section('Type-C (UCSI over pmic_glink)')
            for k, v in d.get('typec', {}).items():
                kv.set(k, v)
            if 'PDOs' not in kv.rows:
                kv.section('USB Power Delivery')
            kv.set('PDOs', '\n'.join(d.get('usb.pdos', [])) or 'none published by UCSI')
            for k, v in d.get('ucsi.raw', {}).items():
                if k.startswith('POWER_SUPPLY_') and k != 'POWER_SUPPLY_NAME':
                    kv.set('ucsi ' + k[13:].lower(), v)
            if 'battmgr usb_type' not in kv.rows:
                kv.section('Charger input (battmgr)')
            kv.set('battmgr usb_type', d.get('usb.raw', {}).get('POWER_SUPPLY_USB_TYPE'))
            kv.set('online', d.get('usb.online'))
            kv.set('VBUS', fmt(d.get('usb.V'), 'V', 3))
            kv.set('current', '%s mA (max %s, input limit %s)' % (
                fmt(d.get('usb.mA'), prec=0), fmt(d.get('usb.mA_max'), prec=0),
                fmt(d.get('usb.mA_limit'), prec=0)))
            if 'gadget' not in kv.rows:
                kv.section('Device controller / gadget')
            for k, v in d.get('udc', {}).items():
                kv.set(k, v)
            kv.set('gadget', '\n'.join(d.get('usb.gadgets', [])) or '-')
            kv.set('usb0', '%s  rx %s kB/s  tx %s kB/s' % (
                d.get('net.usb0.state'), fmt(d.get('net.usb0.rx_kBs'), prec=1),
                fmt(d.get('net.usb0.tx_kBs'), prec=1)))
        return w, upd

    def build_qcom(self):
        kv = KV()
        sleep = BarList(label_w=110, text_w=300)
        irq = BarList(label_w=330, text_w=150)
        charts = vbox(
            self.chart('Subsystem sleep', [('qs.apss', 'APSS'), ('qs.adsp', 'ADSP'),
                                           ('qs.cdsp', 'CDSP'), ('qs.cxsd', 'CXSD'),
                                           ('qs.aosd', 'AOSD'), ('qs.ddr', 'DDR')],
                       '%', ymin=0, ymax=100, prec=0),
            self.chart('Interrupts / context switches', [('sys.intr_s', 'irq/s'),
                                                         ('sys.ctxt_s', 'ctxt/s')], '/s',
                       ymin=0, prec=0))
        left = vbox(kv, framed('qcom_stats subsystem sleep (bar = % asleep over last interval)',
                               sleep),
                    framed('top interrupts / s', irq))
        w = hbox(scrolled(left), charts)

        def upd(d):
            if not kv.rows:
                kv.section('SoC (soc0)')
                for k, v in self.s.static.items():
                    if k.startswith('soc.'):
                        kv.set(k[4:], v)
                kv.set('model', self.s.static.get('model'))
                kv.section('Remote processors')
            for name, state, fw, rec in d.get('qcom.remoteproc', []):
                kv.set('rproc ' + str(name), '%s  %s  recovery %s' % (state, fw, rec))
            if self.s.root:
                sleep.set_rows([(n, p, 100, '%s %%  %d entries  %.0f s total%s%s' % (
                    fmt(p, prec=0), c, tot, '  [asleep]' if a else '',
                    '  %.1f/s' % wk if wk else ''), None, (0.35, 0.8, 0.35))
                    for n, p, c, tot, a, wk in d.get('qcom.sleep', [])])
            else:
                sleep.set_rows([('root needed', None, 1, 'debugfs qcom_stats')])
            irq.set_rows([('%s %s' % (i, n), r, max(x[2] for x in d['irq.top']), '%.0f/s' % r,
                           None, (0.3, 0.7, 1.0)) for i, n, r, tot in d.get('irq.top', [])])
        return w, upd

    def build_net(self):
        kv = KV()
        charts = vbox(
            self.chart('Wi-Fi signal', [('wifi.dBm', 'dBm')], 'dBm', prec=0, minspan=10),
            self.chart('Wi-Fi bitrate', [('wifi.tx_Mbps', 'tx'), ('wifi.rx_Mbps', 'rx')], 'Mbit/s',
                       ymin=0, prec=0),
            self.chart('Throughput', [('net.wlp1s0.rx_kBs', 'wlan rx'), ('net.wlp1s0.tx_kBs', 'wlan tx'),
                                      ('net.usb0.rx_kBs', 'usb0 rx'), ('net.usb0.tx_kBs', 'usb0 tx')],
                       'kB/s', ymin=0, prec=1))
        w = hbox(scrolled(kv), charts)
        w.get_first_child().set_size_request(520, -1)
        w.get_first_child().set_hexpand(False)

        def upd(d):
            if not kv.rows:
                kv.section('Wi-Fi (%s, iw link)' % self.s.wifi.iface)
            for k, v in d.get('wifi.info', {}).items():
                kv.set(k, v)
        return w, upd

    def build_system(self):
        kv = KV()
        charts = vbox(
            self.chart('Memory', [('mem.used_MB', 'used'), ('mem.cached_MB', 'cached'),
                                  ('mem.swap_used_MB', 'swap')], 'MB', ymin=0, prec=0),
            self.chart('Load average', [('sys.load1', '1m'), ('sys.load5', '5m')], '', ymin=0, prec=2),
            self.chart('Pressure (avg10)', [('psi.cpu.some', 'cpu'), ('psi.memory.some', 'mem'),
                                            ('psi.io.some', 'io')], '%', ymin=0, prec=1))
        w = hbox(scrolled(kv), charts)
        w.get_first_child().set_size_request(620, -1)
        w.get_first_child().set_hexpand(False)

        def upd(d):
            if not kv.rows:
                kv.section('Build')
                kv.set('kernel', self.s.static['kernel'])
                kv.set('cmdline', self.s.static['cmdline'])
                kv.section('Runtime')
            kv.set('uptime', fmt_hms(d.get('sys.uptime')))
            kv.set('memory', 'used %s / %s MB  avail %s  shmem %s  swap %s' % (
                fmt(d.get('mem.used_MB'), prec=0), fmt(d.get('mem.total_MB'), prec=0),
                fmt(d.get('mem.avail_MB'), prec=0), fmt(d.get('mem.shmem_MB'), prec=0),
                fmt(d.get('mem.swap_used_MB'), prec=0)))
            kv.set('power profile', '%s (degraded: %s)' % (d.get('sys.profile'),
                                                           d.get('sys.profile_degraded') or 'no'))
            kv.set('suspend', 'mem_sleep %s  ok %s  fail %s  wakeup_count %s' % (
                d.get('sys.mem_sleep'), d.get('sys.suspend_ok'), d.get('sys.suspend_fail'),
                d.get('sys.wakeup_count')))
            kv.set('privileges', 'root' if self.s.root else 'user (debugfs sections disabled)')
        return w, upd

    def build_raw(self):
        srcs = [('DPU atomic state', '%s/state' % self.s.dri_dbg),
                ('DPU crtc-0 status', '%s/crtc-0/status' % self.s.dri_dbg),
                ('GPU status', '%s/gpu' % self.s.dri_dbg),
                ('interconnect summary (non-zero)', DBG + '/interconnect/interconnect_summary'),
                ('regulator summary', DBG + '/regulator/regulator_summary'),
                ('clock summary (enabled)', DBG + '/clk/clk_summary'),
                ('qcom ddr_stats', DBG + '/qcom_stats/ddr_stats'),
                ('/proc/interrupts', '/proc/interrupts'),
                ('/proc/meminfo', '/proc/meminfo'),
                ('wakeup sources', DBG + '/wakeup_sources'),
                ('suspend stats', DBG + '/suspend_stats'),
                ('cpufreq time_in_state (all)', None)]
        dd = Gtk.DropDown.new_from_strings([s[0] for s in srcs])
        auto = Gtk.CheckButton(label='auto-refresh')
        btn = Gtk.Button(label='Refresh')
        tv = Gtk.TextView(editable=False, monospace=True)
        tv.add_css_class('mono')
        state = {'n': 0}

        def load(*_):
            name, path = srcs[dd.get_selected()]
            if path is None:
                out = []
                for p in sorted(glob.glob('/sys/devices/system/cpu/cpufreq/policy*')):
                    out.append('== ' + p)
                    out.append(rd(p + '/stats/time_in_state', '') or '')
                txt = '\n'.join(out)
            else:
                txt = rd(path)
                if txt is None:
                    txt = '(cannot read %s%s)' % (path, '' if self.s.root else ' — run as root')
                elif 'interconnect' in name:
                    txt = '\n'.join(l for l in txt.splitlines()
                                    if not re.search(r'\s0\s+0\s*$', l))
                elif 'clock' in name:
                    lines = txt.splitlines()
                    txt = '\n'.join(lines[:3] + [l for l in lines[3:]
                                                 if len(l.split()) > 2 and l.split()[1] != '0'])
            tv.get_buffer().set_text(txt)
        dd.connect('notify::selected', load)
        btn.connect('clicked', load)
        w = vbox(hbox(dd, btn, auto), scrolled(tv))

        def upd(d):
            state['n'] += 1
            if auto.get_active() and w.get_mapped() and state['n'] % max(1, 2000 // self.interval_ms) == 0:
                load()
        GLib.idle_add(load)
        return w, upd


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--interval', type=int, default=1000, help='sample interval in ms')
    ap.add_argument('--log', help='write every sample to this CSV file')
    ap.add_argument('--screenshot', metavar='DIR', help=argparse.SUPPRESS)
    args = ap.parse_args()
    Monitor(args).run([])


if __name__ == '__main__':
    main()
