#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Activate the qualified camera runtime before desktop camera discovery.

Only additional video-profile names are populated. Native calibration, modules,
boot partitions and system libraries are never replaced by this helper.
"""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

PREFIX = Path('/opt/caihong-camera')
RUN = Path('/run/caihong-camera')
FIRMWARE = Path('/lib/firmware/qcom/sm8650')
ALLOWED = {
    'ife-video-1080.bin', 'ife-video-4k.bin',
    'ipe-video-1080.bin', 'ipe-video-4k.bin',
    'ife-front-video-1080.bin', 'ipe-front-video-1080.bin',
    'ipe-anr-front-preview-1080.bin', 'ipe-anr-front-recording-1080.bin',
    'ipe-anr-preview-1080.bin', 'ipe-anr-preview-4k.bin',
    'ipe-anr-recording-1080.bin', 'ipe-anr-recording-4k.bin',
    'ipe-scale-1080-720.bin',
}


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def atomic_write(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, prefix='.' + path.name,
                                     delete=False) as stream:
        temporary = Path(stream.name)
        stream.write(data)
        stream.flush()
        os.fchmod(stream.fileno(), 0o644)
        os.fsync(stream.fileno())
    try:
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def main():
    config = json.loads((PREFIX / 'share/camera-runtime.json').read_text())
    allowed_releases = set(config.get('kernelReleases') or [config['kernelRelease']])
    if os.uname().release not in allowed_releases:
        # /run is fresh at boot. Also clear activation on an explicit legacy run.
        (RUN / 'desktop.env').unlink(missing_ok=True)
        print('Camera runtime inactive on this kernel; original desktop defaults retained')
        return
    profiles = config['profiles']
    assert {item['name'] for item in profiles} == ALLOWED
    # Check the complete set before publishing any profile or desktop override.
    for item in profiles:
        source = PREFIX / 'share/firmware' / item['name']
        assert sha(source) == item['sha256'], source
        destination = FIRMWARE / item['name']
        assert not destination.exists() or sha(destination) == item['sha256'], destination
    for item in profiles:
        destination = FIRMWARE / item['name']
        if not destination.exists():
            atomic_write(destination, (PREFIX / 'share/firmware' / item['name']).read_bytes())
    directory = os.open(FIRMWARE, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(directory)
    finally:
        os.close(directory)
    RUN.mkdir(mode=0o755, exist_ok=True)
    # The exploratory ISP blacklist remains in place for legacy kernels.
    # Explicit loading here is restricted to the qualified matching kernel,
    # after its entire profile set has been validated and made available.
    (RUN / 'desktop.env').unlink(missing_ok=True)
    (RUN / 'activation.json').unlink(missing_ok=True)
    for module in ('qcom_camera_icp', 'qcom-camera-icp-bps'):
        subprocess.run(['/usr/sbin/modprobe', module], check=True, timeout=20)
    subprocess.run(['/usr/bin/udevadm', 'settle', '--timeout=20'],
                   check=True, timeout=25)
    assert any((node / 'name').read_text().strip() == 'qcom-camera-icp-bps'
               for node in Path('/sys/class/video4linux').glob('video*'))
    atomic_write(RUN / 'desktop.env', (PREFIX / 'camera.env').read_bytes())
    atomic_write(RUN / 'activation.json', (json.dumps({
        'kernel': os.uname().release, 'profiles': profiles,
        'nativeCalibrationUnchanged': True, 'systemLibrariesUnchanged': True,
        'hardwareConverterReady': True,
    }, indent=2) + '\n').encode())
    print('Qualified camera profiles and standard desktop runtime activated')


if __name__ == '__main__':
    main()
