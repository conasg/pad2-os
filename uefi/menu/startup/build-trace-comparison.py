#!/usr/bin/env python3
"""Build a separate v14 trace-rendering comparison from retained v10 sources.

Network-disabled disposable build volume. Original source volume read-only.
No device tools. Requires prior source-reconciliation manifest with 39 file pins.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import uuid

BUILDER='sha256:05c89c3d38fd7dae7a62df9233daa28aa24d16ce9f3b89eac4dce93d9297bfc1'
BASELINE='d1ff604c2f921e71a87b3d06ed0ad16fd63ab2a161e19ef13b3739b5b9efc1f8'


def run(args,**kwargs): return subprocess.run(args,check=True,text=True,**kwargs)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline',type=Path,required=True)
    parser.add_argument('--source-manifest',type=Path,required=True)
    parser.add_argument('--output-dir',type=Path,required=True)
    args=parser.parse_args(); out=args.output_dir.resolve()
    if out.exists(): parser.error('refusing existing output')
    if hashlib.sha256(args.baseline.read_bytes()).hexdigest()!=BASELINE:
        parser.error('baseline identity mismatch')
    manifest=json.loads(args.source_manifest.read_text())
    if not manifest['allMappedSourcesEqual'] or len(manifest['sources'])!=39:
        parser.error('unexpected source reconciliation')
    out.mkdir(parents=True)
    here=Path(__file__).resolve().parent
    shutil.copytree(here,out/'startup-sources',ignore=shutil.ignore_patterns('__pycache__'))
    shutil.copytree(here.parent/'profiling',out/'profile-sources',ignore=shutil.ignore_patterns('__pycache__'))
    shutil.copy2(args.source_manifest,out/'source-reconciliation.json')
    volume='pad2-uefi-trace-rows-'+uuid.uuid4().hex[:12]
    run(['docker','volume','create',volume],capture_output=True)
    with (out/'clone.log').open('w') as log:
        run(['docker','run','--rm','--network','none',
             '-v','pad2-uefi-menu-v10-20261111:/baseline:ro','-v',volume+':/work',
             BUILDER,'bash','-lc','cp -a /baseline/. /work/'],stdout=log,stderr=subprocess.STDOUT)
    script='''set -euo pipefail
cd /work/uefi
python3 - <<'CHECK'
import json,hashlib
from pathlib import Path
manifest=json.loads(Path('/out/source-reconciliation.json').read_text())
for row in manifest['sources']:
    path=Path('/work/uefi')/row['builder']
    assert hashlib.sha256(path.read_bytes()).hexdigest()==row['builderSHA256'],str(path)
print('All 39 retained source pins verified')
CHECK
python3 /profile/apply-profile.py --root /work/uefi
python3 /startup/trace-rows.py --root /work/uefi
export SOURCE_DATE_EPOCH=1794398400
export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-
rm -rf Build/caihongPkg
/work/venv/bin/python build_uefi.py -d caihong -r RELEASE
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd /out/
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd-bootshim /out/
git diff --binary > /out/mu.patch
git -C Mu_Basecore diff --binary > /out/basecore.patch
'''
    with (out/'build.log').open('w') as log:
        run(['docker','run','--rm','--network','none','-v',volume+':/work',
             '-v',str(out/'startup-sources')+':/startup:ro',
             '-v',str(out/'profile-sources')+':/profile:ro','-v',str(out)+':/out',
             BUILDER,'bash','-lc',script],stdout=log,stderr=subprocess.STDOUT)
    with (out/'packaging.log').open('w') as log:
        run([sys.executable,str(here.parent/'profiling/prepare-timing-image.py'),
             '--baseline',str(args.baseline.resolve()),'--firmware-shim',str(out/'SILICIUM_UEFI.fd-bootshim'),
             '--output-dir',str(out/'candidate'),'--output-name','pad2-v14-trace-rows-gzip-avb.img',
             '--variant-note','v13 timing plus equivalent scanline trace rendering in six header copies'],
            stdout=log,stderr=subprocess.STDOUT)
    report={'status':'built offline; not hardware-qualified','workVolume':volume,
            'builder':BUILDER,'network':'none','baselineSHA256':BASELINE,
            'candidate':json.loads((out/'candidate/manifest.json').read_text()),
            'limits':'No device timing or hardware cache behavior qualification.'}
    (out/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__=='__main__': main()
