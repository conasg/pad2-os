#!/usr/bin/env python3
"""Rebuild the retained v10 firmware offline, then prepare the v12 comparison.

Requires the retained private source volume and pinned local builder image. This
is not a clean-room rebuild of the Linux/Android payloads. No device tools run.
The source volume is mounted read-only and copied into a new disposable volume.
The work volume is retained, including on failure, for inspection.
"""
import argparse
import gzip
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import uuid

BUILDER = 'sha256:05c89c3d38fd7dae7a62df9233daa28aa24d16ce9f3b89eac4dce93d9297bfc1'
SOURCE_VOLUME = 'pad2-uefi-menu-v10-20261111'
EXPECTED = {
    'SILICIUM_UEFI.fd': 'edf87660698cff9f11f4d8a832f2cd0ff3dae5c1ba71dbea23a35368ceceebae',
    'SILICIUM_UEFI.fd-bootshim': '3e7158e5ad1ac9cf9b91199d5833ea0c51ccfdfc002579587597b8402f0e49ad',
}


def call(args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    output = args.output_dir.resolve()
    if output.exists():
        parser.error('output directory already exists; refusing to replace evidence')
    preparer = Path(__file__).with_name('prepare-raw-comparison.py')
    spec = importlib.util.spec_from_file_location('raw_comparison', preparer)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    baseline = args.baseline.resolve()
    raw, _ = module.extract(baseline.read_bytes())  # Validates the exact input hash.
    call(['docker', 'image', 'inspect', BUILDER], stdout=subprocess.DEVNULL)
    call(['docker', 'volume', 'inspect', SOURCE_VOLUME], stdout=subprocess.DEVNULL)
    output.mkdir(parents=True)
    work_volume = 'pad2-uefi-reproduce-' + uuid.uuid4().hex[:12]
    report = {'status': 'started', 'builder': BUILDER, 'sourceVolume': SOURCE_VOLUME,
              'workVolume': work_volume, 'network': 'none', 'sourceDateEpoch': 1794398400,
              'scope': 'UEFI firmware rebuilt; original OS payloads preserved, not rebuilt',
              'hardwareQualification': False}
    report_path = output / 'reproduction.json'
    report_path.write_text(json.dumps(report, indent=2) + '\n')
    call(['docker', 'volume', 'create', '--label', 'pad2.task=offline-uefi-reproduction', work_volume],
         stdout=subprocess.DEVNULL)
    call(['docker', 'run', '--rm', '--network', 'none',
          '-v', SOURCE_VOLUME + ':/source:ro', '-v', work_volume + ':/work', BUILDER,
          'bash', '-lc', 'cp -a /source/. /work/'])
    # Only the copied generated target directory is removed. Source stays untouched.
    script = '''set -euo pipefail
cd /work/uefi
export SOURCE_DATE_EPOCH=1794398400
export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-
git rev-parse HEAD > /out/mu-revision.txt
git -C Mu_Basecore rev-parse HEAD > /out/basecore-revision.txt
git diff --binary > /out/mu.patch
git -C Mu_Basecore diff --binary > /out/basecore.patch
/work/venv/bin/python -m pip freeze > /out/python-requirements.lock
clang --version > /out/clang-version.txt
rm -rf Build/caihongPkg
/work/venv/bin/python build_uefi.py -d caihong -r RELEASE
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd /out/
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd-bootshim /out/
'''
    try:
        with (output / 'build.log').open('w') as log:
            call(['docker', 'run', '--rm', '--network', 'none',
                  '-v', work_volume + ':/work', '-v', str(output) + ':/out', BUILDER,
                  'bash', '-lc', script], stdout=log, stderr=subprocess.STDOUT)
        actual = {name: hashlib.sha256((output / name).read_bytes()).hexdigest()
                  for name in EXPECTED}
        if actual != EXPECTED:
            raise RuntimeError('rebuilt firmware differs from the retained v10 firmware')
        original_shim = (output / 'SILICIUM_UEFI.fd-bootshim').read_bytes()
        shim = bytearray(original_shim)
        # The assembler changes image_size at bytes 16..23 to cover OS payloads.
        shim[16:24] = raw[16:24]
        if raw[:len(shim)] != shim:
            raise RuntimeError('rebuilt shim does not match the baseline container prefix')
        normalized = gzip.compress(original_shim, compresslevel=6, mtime=0)
        # RFC 1952 OS byte is informational; canonicalize across Python/zlib hosts.
        normalized = normalized[:9] + b'\xff' + normalized[10:]
        (output / 'SILICIUM_UEFI.fd-bootshim.canonical.gz').write_bytes(normalized)
        call([sys.executable, str(preparer), '--baseline', str(baseline),
              '--output-dir', str(output / 'raw-comparison')], stdout=subprocess.DEVNULL)
        report.update(status='passed', firmwareHashes=actual,
                      rebuiltPrefixMatchesBaselineContainer=True,
                      canonicalGzipSHA256=hashlib.sha256(normalized).hexdigest(),
                      candidate=json.loads((output / 'raw-comparison/manifest.json').read_text()))
    except Exception as error:
        report.update(status='failed', error=str(error))
        raise
    finally:
        report_path.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
