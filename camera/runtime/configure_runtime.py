#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Activate the OnePlus Pad 2 hardware-ISP + AF camera runtime at boot.

Loads the in-tree qcom_camera_icp and qcom-camera-icp-bps modules when present
for the running kernel and publishes /run/caihong-camera/desktop.env for
PipeWire, WirePlumber, and desktop camera clients.
"""
import json
import os
from pathlib import Path
import subprocess
import tempfile

PREFIX = Path('/opt/caihong-camera')
RUN = Path('/run/caihong-camera')
AF_PROFILE = Path('/etc/caihong-camera/af-profile.json')


def atomic_write(path: Path, data: bytes) -> None:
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


def module_available(name: str) -> bool:
    return subprocess.run(
        ['/usr/sbin/modprobe', '-n', '--quiet', name],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    ).returncode == 0


def main() -> None:
    RUN.mkdir(mode=0o755, exist_ok=True)
    (RUN / 'desktop.env').unlink(missing_ok=True)
    (RUN / 'activation.json').unlink(missing_ok=True)

    if not (module_available('qcom_camera_icp') and module_available('qcom-camera-icp-bps')):
        print(f'Hardware ISP modules unavailable for {os.uname().release}; camera runtime inactive')
        return

    for module in ('qcom_camera_icp', 'qcom-camera-icp-bps'):
        subprocess.run(['/usr/sbin/modprobe', module], check=True, timeout=20)
    subprocess.run(['/usr/bin/udevadm', 'settle', '--timeout=20'],
                   check=True, timeout=25)

    has_bps = any(
        (node / 'name').read_text().strip() == 'qcom-camera-icp-bps'
        for node in Path('/sys/class/video4linux').glob('video*')
        if (node / 'name').is_file()
    )
    if not has_bps:
        raise RuntimeError('qcom-camera-icp-bps V4L2 converter device did not appear')

    env_lines = [
        line for line in (PREFIX / 'camera.env').read_text().splitlines()
        if line.strip() and not line.startswith('LIBCAMERA_CAIHONG_AF_PROFILE=')
    ]
    af_active = AF_PROFILE.is_file()
    if af_active:
        env_lines.append(f'LIBCAMERA_CAIHONG_AF_PROFILE={AF_PROFILE}')

    atomic_write(RUN / 'desktop.env', ('\n'.join(env_lines) + '\n').encode())
    atomic_write(RUN / 'activation.json', (json.dumps({
        'kernel': os.uname().release,
        'hardwareConverterReady': True,
        'autofocusProfile': str(AF_PROFILE) if af_active else None,
    }, indent=2) + '\n').encode())
    print(f'OnePlus Pad 2 camera runtime activated for {os.uname().release} (AF={af_active})')


if __name__ == '__main__':
    main()
