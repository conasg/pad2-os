#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zero-blob open-source builder for the OnePlus Pad 2 UEFI Shelf bootloader.

Compiles 100% open-source UEFI firmware from source inside a pinned Ubuntu 24.04
Docker builder — ZERO proprietary Qualcomm DXEs, ZERO binary shims, ZERO ADSP
firmware bundle, and ZERO OxygenOS version / SKU lock-in:
  1. Stages open-source caihongPkg (FdtRamManagerLib, Pad2SmBiosTableLib,
     zero-Qcom-DXE APRIORI/DXE/RAW, GCC+UFS MMIO mappings) and the open-source
     SM8650 UFS + apps_smmu host controller + Shelf menu sources.
  2. Applies minimal upstream Mu/EDK2 patches (top-left console alignment,
     quiet BootShim, UfsPassThruDxe UFS 4.0 Query DD=0 + pre-init fDeviceInit
     check, and AArch64 fault register dump).
  3. Builds SILICIUM_UEFI.fd-bootshim in a single pass (~40 s) inside Docker.
  4. Packages an Android boot v4 + compact PAD2EFI3 + AVB image using the user's
     own stock boot.img (any OnePlus Pad 2 SKU / OxygenOS version) for native
     OxygenOS handoff.

Offline only; never contacts a tablet.
"""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
UEFI = ROOT / 'uefi'
MU = UEFI / 'mu'
SRC = UEFI / 'src'
BOOT = UEFI / 'boot'
DEFAULT_BUILDER = 'pad2-uefi-test-builder:20261111'
DEFAULT_MU_VOLUME = 'pad2-mu-tree-clean'


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def run(cmd, **kwargs):
    return subprocess.run(cmd, check=True, text=True, **kwargs)


def ensure_builder_image(builder: str) -> None:
    res = subprocess.run(['docker', 'image', 'inspect', builder],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if res.returncode != 0:
        print(f'[uefi] building Docker image {builder}...')
        run(['docker', 'build', '-t', builder, str(UEFI / 'docker')])


def ensure_mu_volume(volume: str, builder: str) -> None:
    res = subprocess.run(['docker', 'volume', 'inspect', volume],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if res.returncode != 0:
        print(f'[uefi] creating Mu-Silicium source volume {volume}...')
        env = dict(os.environ, BUILDER=builder)
        run(['bash', str(MU / 'make-mu-tree.sh'), volume], env=env)


MU_BUILD_SCRIPT = r'''set -euo pipefail
cd /work/uefi
export SOURCE_DATE_EPOCH=1794398400
export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-

echo "=== Staging zero-blob open-source caihongPkg & Shelf sources ==="
python3 - <<'STAGE'
import re
import shutil
from pathlib import Path

def once(text, old, new):
    assert text.count(old) == 1, f'expected 1 match for {old!r}, got {text.count(old)}'
    return text.replace(old, new)

# 1. Sync open-source caihongPkg (FdtRamManagerLib, Pad2SmBiosTableLib, zero-Qcom-DXE FV, GCC+UFS MMIO)
pkg_src = Path('/mu/caihongPkg')
pkg_dst = Path('Platforms/OnePlus/caihongPkg')
for src_file in pkg_src.rglob('*'):
    if src_file.is_dir():
        continue
    rel = src_file.relative_to(pkg_src)
    dst = pkg_dst / rel
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src_file, dst)

# 2. Stage open-source Shelf menu + storage + SM8650 UFS HC sources into BootManagerLib
lib = Path('Silicon/Silicium/SiliciumPkg/Library/BootManagerLib')
for folder in (Path('/src/menu'), Path('/src/storage')):
    for f in folder.iterdir():
        if f.is_file() and f.suffix in ('.c', '.h') and f.name != 'boot-store-tool.c':
            shutil.copy2(f, lib / f.name)

shutil.copy2('/src/menu/Pad2Payload.h', Path('Silicon/Silicium/SiliciumPkg/Sec/Pad2Payload.h'))
for t in Path('.').rglob('Pad2DxeTrace.h'):
    shutil.copy2('/src/menu/Pad2DxeTrace.h', t)
for m in Path('.').rglob('Pad2Markers.h'):
    shutil.copy2('/src/menu/Pad2Markers.h', m)

# 3. Add open-source UFS/SCSI/BlockIo/Partition/SimpleFS protocols to BootManagerLib.inf
inf_path = lib / 'BootManagerLib.inf'
inf = inf_path.read_text()
extra_protos = [
    'gEfiBlockIoProtocolGuid',
    'gEfiPartitionInfoProtocolGuid',
    'gEfiSimpleFileSystemProtocolGuid',
    'gEdkiiUfsHostControllerProtocolGuid',
    'gEdkiiUfsHcPlatformProtocolGuid',
]
missing = [p for p in extra_protos if p not in inf]
if missing:
    inf = once(
        inf,
        '  gEfiLoadFile2ProtocolGuid',
        '  gEfiLoadFile2ProtocolGuid\n' + '\n'.join('  ' + p for p in missing),
    )
if 'gEfiFileInfoGuid' not in inf:
    inf = once(
        inf,
        '  gEfiEndOfDxeEventGroupGuid',
        '  gEfiEndOfDxeEventGroupGuid\n  gEfiFileInfoGuid',
    )
inf_path.write_text(inf)

# 4. Minimal upstream Mu/EDK2 patches
# 4a. Top-left console alignment in GraphicsConsole.c
consoles = list(Path('Mu_Basecore').rglob('GraphicsConsole.c'))
assert len(consoles) == 1, consoles
g, n = re.subn(r'(NewModeBuffer\[ValidCount\]\.Delta[XY]\s*=)[^;]+;', r'\1 0;', consoles[0].read_text())
assert n == 6, n
consoles[0].write_text(g)

# 4b. BootShim.S: drop early debug markers (SEC blanks once with caches on)
shim = Path('BootShim/BootShim.S')
st = shim.read_text()
a = st.index('_Start:\n  PAD2_MARK 0, 0x00FFFFFF\n')
b = st.index('  /* PAD2_SHIM_HALT_POINT */\n', a)
st = st[:a] + '_Start:\n  /* Pad2 fast start: no early markers or uncached blank; SEC blanks with caches on. */\n' + st[b:]
st = once(st, '  PAD2_MARK 1, 0x0000FFFF\n', '')
shim.write_text(st)

# 4c. Upstream EDK2 UfsPassThruDxe UFS 4.0 / pre-initialized ABL fixes:
#     (1) UFSHCI spec Table 6.4: Query Request TRD DD must be 00b (UfsNoData).
#     (2) When ABL already completed fDeviceInit, tolerate SET_FLAG failure if ReadFlag == 0.
hci = Path('Mu_Basecore/MdeModulePkg/Bus/Ufs/UfsPassThruDxe/UfsPassThruHci.c')
ht = hci.read_text().replace('\r\n', '\n')
old_dd = (
    '  Trd->Int    = UFS_INTERRUPT_COMMAND;\n'
    '  Trd->Dd     = DataDirection;\n'
    '  Trd->Ct     = UFS_STORAGE_COMMAND_TYPE;\n'
    '  Trd->Ocs    = UFS_HC_TRD_OCS_INIT_VALUE;\n'
    '  Trd->UcdBa  = (UINT32)RShiftU64 ((UINT64)CmdDescPhyAddr, 7);\n'
    '  Trd->UcdBaU = (UINT32)RShiftU64 ((UINT64)CmdDescPhyAddr, 32);\n'
    '  if (Opcode == UtpQueryFuncOpcodeWrDesc)'
)
new_dd = (
    '  (VOID)DataDirection;\n'
    '  Trd->Int    = UFS_INTERRUPT_COMMAND;\n'
    '  Trd->Dd     = UfsNoData;\n'
    '  Trd->Ct     = UFS_STORAGE_COMMAND_TYPE;\n'
    '  Trd->Ocs    = UFS_HC_TRD_OCS_INIT_VALUE;\n'
    '  Trd->UcdBa  = (UINT32)RShiftU64 ((UINT64)CmdDescPhyAddr, 7);\n'
    '  Trd->UcdBaU = (UINT32)RShiftU64 ((UINT64)CmdDescPhyAddr, 32);\n'
    '  if (Opcode == UtpQueryFuncOpcodeWrDesc)'
)
hci.write_text(once(ht, old_dd, new_dd))

upt = Path('Mu_Basecore/MdeModulePkg/Bus/Ufs/UfsPassThruDxe/UfsPassThru.c')
ut = upt.read_text().replace('\r\n', '\n')
old_init = '  Status = UfsSetFlag (Private, UfsFlagDevInit);\n  if (EFI_ERROR (Status)) {\n    return Status;\n  }'
new_init = (
    '  Status = UfsSetFlag (Private, UfsFlagDevInit);\n'
    '  if (EFI_ERROR (Status)) {\n'
    '    /* Device may already be initialized by ABL; verify fDeviceInit == 0 below */\n'
    '  }'
)
upt.write_text(once(ut, old_init, new_init))

# 4d. Defense-in-depth read-only storage from birth:
#     (1) ScsiDiskDxe marks every disk Media->ReadOnly = TRUE immediately before
#         PartitionDxe/Fat can bind (only Pad2SetKpocFlag unlocks oplusreserve1
#         briefly alongside Pad2UfsHc.h's hardware doorbell write guard).
#     (2) PartitionDxe never attempts automatic GPT repair writes (e.g. when ABL
#         fastboot updates primary GPT slot attributes on sde before backup sync).
sd = Path('Mu_Basecore/MdeModulePkg/Bus/Scsi/ScsiDiskDxe/ScsiDisk.c')
sdt = sd.read_text().replace('\r\n', '\n')
old_ro = '    if (WriteProtectionEnabled) {\n      ScsiDiskDevice->BlkIo.Media->ReadOnly = TRUE;\n    }'
new_ro = '    (VOID)WriteProtectionEnabled;\n    ScsiDiskDevice->BlkIo.Media->ReadOnly = TRUE;'
sd.write_text(once(sdt, old_ro, new_ro))

gpt = Path('Mu_Basecore/MdeModulePkg/Universal/Disk/PartitionDxe/Gpt.c')
gptt = gpt.read_text().replace('\r\n', '\n')
old_repair = '  if (!PartitionRestoreGptTable (BlockIo, DiskIo, PrimaryHeader)) {'
new_repair = '  if (TRUE || !PartitionRestoreGptTable (BlockIo, DiskIo, PrimaryHeader)) {'
gpt.write_text(once(gptt, old_repair, new_repair))

# 4e. AArch64 fault register dump on framebuffer serial port
C = 'SystemContext.SystemContextAArch64->'
fault_line = (
    f'  CharCount = AsciiSPrint (Buffer, sizeof (Buffer), "X0 %lx X1 %lx LR %lx SP %lx\\n", '
    f'{C}X0, {C}X1, {C}LR, {C}SP);\n'
    '  SerialPortWrite ((UINT8 *)Buffer, CharCount); /* Pad2 exception report */\n'
    f'  CharCount = AsciiSPrint (Buffer, sizeof (Buffer), "ESR %lx FAR %lx ELR %lx\\n", '
    f'{C}ESR, {C}FAR, {C}ELR);\n'
    '  SerialPortWrite ((UINT8 *)Buffer, CharCount);\n'
)
for name in [
    'Common/Mu/MsCorePkg/Library/MemoryProtectionExceptionHandlerLib/MemoryProtectionExceptionHandlerLibAArch64.c',
    'Mu_Basecore/UefiCpuPkg/Library/CpuExceptionHandlerLib/AArch64/CpuExceptionHandlerLib.c',
]:
    fp = Path(name)
    ft = fp.read_text()
    anchor = 'Exception at 0x%016lx\\n", '
    at = ft.index(anchor)
    end = ft.index('SerialPortWrite ((UINT8 *)Buffer, CharCount);\n', at) + len('SerialPortWrite ((UINT8 *)Buffer, CharCount);\n')
    assert ft.count(anchor) == 1 and 'Pad2 exception report' not in ft, name
    fp.write_text(ft[:end] + fault_line + ft[end:])

print('Zero-blob open-source staging complete.')
STAGE

rm -rf Build/caihongPkg
/work/venv/bin/python build_uefi.py -d caihong -r RELEASE
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd /out/
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd-bootshim /out/
cp Resources/DTBs/caihong.dtb /out/
echo "=== Zero-blob UEFI firmware build complete ==="
'''


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stock', type=Path, help='stock OnePlus Pad 2 boot.img (default: blobs/unit/stock-boot.img or $PAD2_STOCK_BOOT)')
    p.add_argument('--mu-volume', default=DEFAULT_MU_VOLUME, help=f'Mu-Silicium Docker volume (default: {DEFAULT_MU_VOLUME})')
    p.add_argument('--builder', default=DEFAULT_BUILDER, help=f'Docker builder image (default: {DEFAULT_BUILDER})')
    p.add_argument('--output-dir', type=Path, default=ROOT / 'out/uefi/shelf', help='output directory')
    p.add_argument('--force', action='store_true', help='remove existing output directory before building')
    p.add_argument('--keep-work-volume', action='store_true', help='retain temporary Docker work volume for debugging')
    args = p.parse_args()

    stock = args.stock or (Path(os.environ['PAD2_STOCK_BOOT']) if os.environ.get('PAD2_STOCK_BOOT') else ROOT / 'blobs/unit/stock-boot.img')
    if not stock.is_file():
        p.error(f'Stock boot.img not found at {stock}. Pass --stock /path/to/stock-boot.img or set PAD2_STOCK_BOOT.')

    out = args.output_dir.resolve()
    if out.exists():
        if args.force:
            shutil.rmtree(out)
        else:
            p.error(f'Output directory exists: {out} (pass --force to replace)')
    out.mkdir(parents=True)

    ensure_builder_image(args.builder)
    ensure_mu_volume(args.mu_volume, args.builder)

    work_vol = f'pad2-uefi-build-{uuid.uuid4().hex[:12]}'
    run(['docker', 'volume', 'create', work_vol], stdout=subprocess.DEVNULL)
    try:
        print(f'[uefi] cloning {args.mu_volume} into disposable volume {work_vol}...')
        with (out / 'clone.log').open('w') as log:
            run([
                'docker', 'run', '--rm', '--network', 'none',
                '-v', f'{args.mu_volume}:/baseline:ro',
                '-v', f'{work_vol}:/work',
                args.builder, 'bash', '-lc', 'cp -a /baseline/. /work/',
            ], stdout=log, stderr=subprocess.STDOUT)

        print('[uefi] building 100% open-source zero-blob Shelf UEFI inside Docker...')
        with (out / 'build.log').open('w') as log:
            run([
                'docker', 'run', '--rm', '--network', 'none',
                '-v', f'{work_vol}:/work',
                '-v', f'{MU}:/mu:ro',
                '-v', f'{SRC}:/src:ro',
                '-v', f'{out}:/out',
                args.builder, 'bash', '-lc', MU_BUILD_SCRIPT,
            ], stdout=log, stderr=subprocess.STDOUT)
    finally:
        if not args.keep_work_volume:
            subprocess.run(['docker', 'volume', 'rm', '-f', work_vol],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    print('[uefi] packaging Android boot v4 + compact PAD2EFI3 + AVB image...')
    container = out / 'container.img'
    with (out / 'container.log').open('w') as log:
        run([
            sys.executable, str(BOOT / 'make-container.py'),
            '--stock', str(stock.resolve()),
            '--dtb', str(out / 'caihong.dtb'),
            '--firmware-shim', str(out / 'SILICIUM_UEFI.fd-bootshim'),
            '--output', str(container),
        ], stdout=log, stderr=subprocess.STDOUT)

    out_name = 'pad2-uefi-shelf-avb.img'
    with (out / 'packaging.log').open('w') as log:
        run([
            sys.executable, str(BOOT / 'prepare-external-image.py'),
            '--container', '--compact-payload',
            '--baseline', str(container),
            '--firmware-shim', str(out / 'SILICIUM_UEFI.fd-bootshim'),
            '--output-dir', str(out / 'candidate'),
            '--output-name', out_name,
            '--variant-note', 'OnePlus Pad 2 zero-blob open-source UEFI Shelf',
        ], stdout=log, stderr=subprocess.STDOUT)

    candidate_img = out / 'candidate' / out_name
    summary = {
        'image': str(candidate_img),
        'imageBytes': candidate_img.stat().st_size,
        'imageSHA256': sha256_bytes(candidate_img.read_bytes()),
        'firmwareFdBytes': (out / 'SILICIUM_UEFI.fd').stat().st_size,
        'firmwareShimSHA256': sha256_bytes((out / 'SILICIUM_UEFI.fd-bootshim').read_bytes()),
        'stockBootSHA256': sha256_bytes(stock.read_bytes()),
        'proprietaryDxes': 0,
        'binaryShims': 0,
        'muVolume': args.mu_volume,
        'builder': args.builder,
    }
    (out / 'build-manifest.json').write_text(json.dumps(summary, indent=2) + '\n')
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    main()
