#!/usr/bin/env python3
"""Bind rebuilt AF userspace to an explicitly supplied unit calibration/module.

Run in the ARM64 builder against the rebuilt staging tree before dpkg-deb.
This never reads a connected tablet or installs anything.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--staging', type=Path, required=True)
p.add_argument('--profile', type=Path, required=True)
p.add_argument('--actuator', type=Path, required=True, help='New matching, uncompressed gt9772.ko')
a = p.parse_args()
profile = json.loads(a.profile.read_text())
if not profile.get('soc_serial') or profile.get('sensor') != 'sc1320cs' or profile.get('actuator') != 'gt9772':
    p.error('A calibrated SC1320CS/GT9772 profile for the destination unit is required')
notes = subprocess.check_output(['readelf', '-n', str(a.actuator)], text=True)
match = re.search(r'Build ID: ([0-9a-f]+)', notes)
if not match:
    p.error('Actuator module has no GNU build ID')
modinfo = subprocess.check_output(['readelf', '-p', '.modinfo', str(a.actuator)], text=True)
release = re.search(r'vermagic=(\S+)', modinfo)
if not release:
    p.error('Actuator module has no kernel release in vermagic')
prefix = a.staging / 'opt/caihong-camera-af-probe'
profile['kernel_release'] = release.group(1)
profile['actuator_build_id'] = match.group(1)
data = (json.dumps(profile, indent=2) + '\n').encode()
(prefix / 'share/af-profile.yaml').write_bytes(data)
library_hash = hashlib.sha256((prefix / 'lib/libcamera.so.0.7.2').read_bytes()).hexdigest()
activation = prefix / 'bin/activate_desktop.py'
text = activation.read_text()
text, count = re.subn(r"hexdigest\(\)!='[0-9a-f]{64}'", lambda m: "hexdigest()!='" +
                     (hashlib.sha256(data).hexdigest() if m.start() < text.index('hashlib.sha256(library_bytes)') else library_hash) + "'", text)
if count != 2:
    raise SystemExit('Activation source changed; review the two artifact guards')
activation.write_text(text)
print('AF guards bound to the supplied unit profile and rebuilt artifacts; physical AF qualification still required.')
