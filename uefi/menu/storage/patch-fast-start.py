#!/usr/bin/env python3
"""Faster start to the menu (--fast-start), applied after patch-boot-mode.py.

Measured with the timing build (build/uefi-timing-20261118/v51-profile-r1/run1): shim
entry to the first menu paint took 3.19 s, of which
- 1.69 s was Qualcomm's QcomChargerDxe. The stock XBL firmware that runs ABL has its own
  copy, which already did the battery/charger checks this boot; ours repeated them,
  including the wait on the charger firmware link. Nothing in our image depends on it
  (its depex and ChargerExDxe's are TRUE; no Pad2 code uses either), so both are left
  out. Linux and Android run their own charging.
- ~0.5 s was the BootShim blanking the 25 MB splash buffer with the MMU off, a 16-byte
  store and a cache clean at a time. SEC's stage-5 marker (patch-boot-mode.py) blanks it
  again with caches on, so the shim's pass is dropped; ABL's last screen stays up a
  moment longer instead.
"""
from pathlib import Path
import os


def once(text, old, new):
    assert text.count(old) == 1, old
    return text.replace(old, new)


for inc in ('APRIORI.inc', 'DXE.inc'):
    hits = list(Path('.').rglob(inc))
    hits = [p for p in hits if 'caihong' in str(p).lower()]
    assert len(hits) == 1, (inc, hits)
    p = hits[0]
    t = p.read_text()
    # USB builds keep both: the USB session calls ChargerExDxe's protocol (the
    # "USB power controller" prerequisite), qualified with QcomChargerDxe loaded.
    keep = os.environ.get('PAD2_USB_FIRMWARE') == '1' and os.environ.get('PAD2_USB_CHARGER_ON_DEMAND') != '1'
    for name in (() if keep else ('QcomChargerDxe/QcomChargerDxeLA.inf', 'ChargerExDxe/ChargerExDxe.inf')):
        line = f'  INF Binaries/caihong/QcomPkg/Drivers/{name}\n'
        t = once(t, line, f'  # Pad2 fast start: {name} omitted (stock XBL already ran it)\n')
    p.write_text(t)

shim = Path('BootShim/BootShim.S')
t = shim.read_text()
a = t.index('  /* Pad2 boot-mode build: blank the 3000x2120 BGRX splash buffer. */\n')
b = t.index('  dsb sy\n', a) + len('  dsb sy\n')
shim.write_text(t[:a] + '  /* Pad2 fast start: no blank here; SEC blanks with caches on. */\n' + t[b:])
print('fast start applied' + (' (charger drivers kept for USB)' if keep else ''))
