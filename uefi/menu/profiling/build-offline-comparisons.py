#!/usr/bin/env python3
"""Reproduce the baseline/raw comparison, then build the separate timing image.

Uses only the retained local source volume, pinned builder and supplied v10
artifact. Network is disabled in every container. No device tools are invoked.
"""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import sys

TIMING_SHA = '1631cc74249051fb2278e9bd90be092339823770f541efffb133913d024915e4'


def run(args, **kwargs):
    return subprocess.run(args, check=True, text=True, **kwargs)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline', type=Path, required=True)
    p.add_argument('--output-dir', type=Path, required=True)
    args = p.parse_args()
    out = args.output_dir.resolve()
    if out.exists():
        p.error('output directory exists; refusing to overwrite evidence')
    here = Path(__file__).resolve().parent
    baseline_tool = here.parent / 'tools/reproduce-baseline.py'
    spec = importlib.util.spec_from_file_location('baseline_builder', baseline_tool)
    baseline_builder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(baseline_builder)
    out.mkdir(parents=True)
    with (out/'baseline-reproduction.log').open('w') as log:
        run([sys.executable,str(baseline_tool),'--baseline',str(args.baseline.resolve()),
             '--output-dir',str(out/'reference')],stdout=log,stderr=subprocess.STDOUT)
    baseline_report = json.loads((out/'reference/reproduction.json').read_text())
    volume = baseline_report['workVolume']
    timing = out/'timing'
    timing.mkdir()
    shutil.copytree(here,timing/'profile-sources',ignore=shutil.ignore_patterns('__pycache__'))
    script = '''set -euo pipefail
cd /work/uefi
python3 /profile/apply-profile.py --root /work/uefi
export SOURCE_DATE_EPOCH=1794398400
export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-
rm -rf Build/caihongPkg
/work/venv/bin/python build_uefi.py -d caihong -r RELEASE
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd /out/
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd-bootshim /out/
git diff --binary > /out/mu.patch
git -C Mu_Basecore diff --binary > /out/basecore.patch
'''
    with (timing/'build.log').open('w') as log:
        run(['docker','run','--rm','--network','none','-v',volume+':/work',
             '-v',str(timing/'profile-sources')+':/profile:ro','-v',str(timing)+':/out',
             baseline_builder.BUILDER,'bash','-lc',script],stdout=log,stderr=subprocess.STDOUT)
    with (timing/'packaging.log').open('w') as log:
        run([sys.executable,str(here/'prepare-timing-image.py'),
             '--baseline',str(args.baseline.resolve()),'--firmware-shim',str(timing/'SILICIUM_UEFI.fd-bootshim'),
             '--output-dir',str(timing/'candidate')],stdout=log,stderr=subprocess.STDOUT)
    image = timing/'candidate/pad2-v13-timing-gzip-avb.img'
    actual = hashlib.sha256(image.read_bytes()).hexdigest()
    if actual != TIMING_SHA:
        raise RuntimeError('timing image differs from reviewed offline artifact: '+actual)
    with (timing/'host-tests.log').open('w') as log:
        executable=timing/'test-profile'
        fixture=timing/'synthetic-profile.bin'
        run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
             str(here/'test-profile.c'),'-o',str(executable)],stdout=log,stderr=subprocess.STDOUT)
        run([str(executable),str(fixture)],stdout=log,stderr=subprocess.STDOUT)
        run([sys.executable,str(here/'test-profile.py'),str(fixture)],stdout=log,stderr=subprocess.STDOUT)
    inputs={str(f.relative_to(here)):hashlib.sha256(f.read_bytes()).hexdigest()
            for f in sorted(here.rglob('*')) if f.is_file() and '__pycache__' not in f.parts}
    report={'status':'passed offline; neither comparison is hardware-qualified',
            'baselineRebuiltByteIdentically':True,'builder':baseline_builder.BUILDER,
            'workVolume':volume,'network':'none','timingImageSHA256':actual,
            'rawImageSHA256':baseline_report['candidate']['imageSHA256'],
            'profilingSourceSHA256':inputs,'hostRecorderAndDecoderTests':'passed',
            'scope':'Firmware rebuilt. Existing OS payloads preserved, not rebuilt. No tablet operations.'}
    (out/'comparisons.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__=='__main__':main()
