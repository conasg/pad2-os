#!/usr/bin/env python3
"""Repackage v52 offline and compare both complete AVB images to known hashes."""
from contextlib import redirect_stdout
import hashlib
import importlib.util
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    here = Path(__file__).resolve().parent
    build = here.parents[2] / 'build'
    v52 = build / 'uefi-fast-20261118/v52-r1'
    shim = v52 / 'SILICIUM_UEFI.fd-bootshim'
    scratch = build / 'compact-payload-20261119'
    scratch.mkdir(exist_ok=True)
    os.environ['TMPDIR'] = str(scratch)
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location('packager', here / 'prepare-external-image.py')
    packager = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(packager)

    with tempfile.TemporaryDirectory(dir=scratch) as directory:
        work = Path(directory)
        baseline = work / 'container.img'
        subprocess.run([sys.executable, here / 'make-container.py',
                        '--stock', build / 'stock-1301/boot.img', '--dtb', v52 / 'caihong.dtb',
                        '--firmware-shim', shim, '--output', baseline], check=True,
                       stdout=subprocess.DEVNULL)
        for name, flags, expected in [
            ('default', [], '02bb2a3bddda3b8016a23b2719d12273710a1fe01e3ef23d063b1c8b5752a308'),
            ('compact', ['--compact-payload'], 'c286bbdad8879a5f889ff782aa1c67421b8c5e4400ae67f2980c39a5269a7ee7'),
        ]:
            output = work / name
            with redirect_stdout(io.StringIO()):
                packager.main(['--container', '--baseline', str(baseline),
                               '--firmware-shim', str(shim), '--output-dir', str(output),
                               '--output-name', 'boot.img', *flags])
            digest = hashlib.sha256((output / 'boot.img').read_bytes()).hexdigest()
            if digest != expected:
                raise AssertionError(f'{name}: expected {expected}, got {digest}')
            print(f'PASS {name} sha256={digest}')


if __name__ == '__main__':
    main()
