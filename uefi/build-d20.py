#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Self-contained source build for the OnePlus Pad 2 UEFI d20 boot image.

Builds every component from source + blobs/ inside a pinned Ubuntu 24.04 Docker
builder (no prebuilt build/ artifacts, no host compiler dependence, no leaked
Docker volumes):
  1. Packs the 60 ADSP firmware segments from blobs/firmware/qcom/sm8650/.
  2. Compiles the 5 Qualcomm DXE shims + integrated UFSDxe from blobs/uefi/
     inside the pinned Docker builder (clang-18 + ld.lld-18).
  3. Compiles the 6 standard EDK2 drivers (DiskIoDxe, PartitionDxe, Fat,
     XhciDxe, UsbBusDxe, UsbMassStorageDxe) directly from the Mu-Silicium tree.
  4. Compiles the d20 Shelf menu (fast-start, USB hot-plug gate r6, on-demand
     charger drivers, quiet USB teardown, native allow_kpoc shutdown, SMBIOS
     OnePlus Pad 2) and packages a compact PAD2EFI3 Android boot v4 + AVB image.

Offline only; never contacts a tablet.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
UEFI = ROOT / 'uefi'
MENU = UEFI / 'menu'
BLOBS_UEFI = ROOT / 'blobs/uefi'
BLOBS_FW = ROOT / 'blobs/firmware/qcom/sm8650'
DEFAULT_BUILDER = 'pad2-uefi-test-builder:20261111'
DEFAULT_MU_VOLUME = 'pad2-mu-tree-clean'

# Pinned SHA-256s of unmodified stock 1301 DXEs (safety guard for binary RVAs).
STOCK_PINS = {
    'UFSDxe/UFSDxe.patched.efi': '964ee3a32a8825a78ae4567413bafe188bb6242eed82a3a63976217bcc1b2276',
    'VcsDxe/VcsDxe.efi': '4caf403f422460b4857265d016e6aa44dbbf0c1d491b92be834380f77866464e',
    'GLinkDxe/GLinkDxe.efi': 'f8f9778affcfbadf0fcd7e279eda5e949064e73e0bc88b55ec10ffb5eab5cb72',
    'PmicGlinkDxe/PmicGlinkDxe.efi': '5b398538d48b9db4465b7b4d8198a6e16a47d46040aef5a034eed249c84c4bd2',
    'XhciPciEmulationDxe/XhciPciEmulationDxe.efi': '93ab53024f26a49ee73e4541a687986e1117a257bab30f62791404e41753af89',
    'PILProxyDxe/PILProxyDxe.efi': 'a603e3d48cbcd709b8ae91b9a1b3c739ec73c208fc419ad45927a91a3357c63e',
    'UsbConfigDxe/UsbConfigDxe.efi': '1a2cad0c3860e983b855de5c5ded8e77a32cea525f0a4715c18579692bd4963a',
    'QcomChargerDxe/QcomChargerDxeLA.efi': '9435cfdbc7d9d3ee600a7b6c8f9832d07a77b9b1a8dbc736a4c98ba389944065',
    'ChargerExDxe/ChargerExDxe.efi': 'ee463b1eecc6195f7e89ca5185f0920b630a8e960ec43ed1c7ef5d3f710f3992',
    'SmemDxe/SmemDxe.efi': 'cc8d958a7fe5a01e31c0eddb52e2f11747adebf36273bf103c48ae531a1e5c79',
    'IPCCDxe/IPCCDxe.efi': '9a022d49174c555b3a298fbcbd1783df87154226cbc78368b93e5db273f16539',
    'Smp2pDxe/Smp2pDxe.efi': '640ff00e68920d1447564d42267a203b9aea0dab2fbcb52e2db9670264ef8e70',
}
INTEGRATED_UFS_PIN = '9f99a10ade9b176c448eec71871962a89d7b754693665d4adba985e107855d50'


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
        run(['bash', str(MENU / 'make-mu-tree.sh'), volume], env=env)


def verify_stock_blobs() -> Path:
    drivers = BLOBS_UEFI / 'QcomPkg/Drivers'
    if not drivers.is_dir():
        raise RuntimeError(f'Missing {drivers}; populate blobs/uefi/ first.')
    for rel, pin in STOCK_PINS.items():
        path = drivers / rel
        if not path.is_file():
            raise RuntimeError(f'Missing stock DXE blob: {path}')
        actual = sha256_bytes(path.read_bytes())
        if actual != pin:
            raise RuntimeError(f'Stock DXE SHA-256 mismatch for {rel}: {actual} != {pin}')
    return drivers


def build_adsp_firmware_bundle(out_dir: Path) -> dict:
    """Pack the 60 ADSP firmware segments from blobs/firmware/qcom/sm8650/."""
    pat = re.compile(r'^(adsp|adsp_dtb)\.(b\d\d|mdt)$')
    files = sorted(p for p in BLOBS_FW.iterdir() if p.is_file() and pat.match(p.name))
    if len(files) != 60:
        raise RuntimeError(f'Expected 60 ADSP firmware files in {BLOBS_FW}, found {len(files)}')
    blob = bytearray()
    records = []
    for p in files:
        data = p.read_bytes()
        blob.extend(bytes((-len(blob)) % 16))
        offset = len(blob)
        blob.extend(data)
        records.append({
            'name': p.name,
            'offset': offset,
            'size': len(data),
            'sha256': sha256_bytes(data),
        })
    if len(blob) >= 0x4000000:
        raise RuntimeError(f'ADSP firmware bundle too large: {len(blob)} bytes')
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / 'firmware.bin').write_bytes(blob)
    lines = [
        '/* Generated from blobs/firmware/qcom/sm8650/. */',
        '#define PAD2_FIRMWARE_SOURCE_OFFSET 0x200000ULL',
        f'#define PAD2_FIRMWARE_SOURCE_BYTES {len(blob)}ULL',
        'typedef struct { CONST CHAR8 *Name; UINT32 Offset,Bytes; UINT8 Digest[32]; } PAD2_FW_FILE;',
        'STATIC CONST PAD2_FW_FILE mPad2FirmwareFiles[]={',
    ]
    for r in records:
        digest = ','.join('0x' + r['sha256'][i:i + 2] for i in range(0, 64, 2))
        lines.append('{"%s",%d,%d,{%s}},' % (r['name'], r['offset'], r['size'], digest))
    lines.append('};')
    (out_dir / 'Pad2FirmwareSourceData.h').write_text('\n'.join(lines) + '\n')
    meta = {
        'sha256': sha256_bytes(bytes(blob)),
        'bytes': len(blob),
        'fileCount': len(records),
    }
    (out_dir / 'manifest.json').write_text(json.dumps(meta, indent=2) + '\n')
    return meta


def build_integrated_ufs(drivers: Path, out_file: Path) -> bytes:
    """Apply the 5-instruction v47/d20 integration patch to UFSDxe.patched.efi."""
    b = bytearray((drivers / 'UFSDxe/UFSDxe.patched.efi').read_bytes())

    def put(rva: int, before: int, after: int) -> None:
        actual = struct.unpack_from('<I', b, rva)[0]
        if actual != before:
            raise RuntimeError(f'UFSDxe instruction mismatch at {hex(rva)}: {hex(actual)} != {hex(before)}')
        struct.pack_into('<I', b, rva, after)

    put(0x4228, 0xb00000a0, 0x900000f5)  # adrp x21, 0x20000
    put(0x422c, 0x910223e1, 0x140000ee)  # b 0x45e4: skip WP/RPMB/listeners/async setup
    put(0x39ec, 0xa9be7bfd, 0xd65f03c0)  # listener notification callback: ret
    put(0x3f48, 0x9109a063, 0xaa1f03e3)  # global handle: no private protocols
    put(0x41c8, 0xa90027fb, 0xaa1f03e5)  # per LUN: BlockIo + DevicePath only
    data = bytes(b)
    if sha256_bytes(data) != INTEGRATED_UFS_PIN:
        raise RuntimeError(f'UFSDxe integrated SHA-256 mismatch: {sha256_bytes(data)}')
    out_file.write_bytes(data)
    return data


SHIM_BUILD_SCRIPT = r"""
import hashlib, json, struct, subprocess
from pathlib import Path

drivers = Path('/blobs/QcomPkg/Drivers')
shutdown = Path('/menu/shutdown')
usb = Path('/menu/usb')
out = Path('/out/shims')
out.mkdir(parents=True, exist_ok=True)

def read_elf_symbols(elf_path: Path) -> tuple[dict[str, int], int]:
    e = elf_path.read_bytes()
    shoff = struct.unpack_from('<Q', e, 40)[0]
    shnum = struct.unpack_from('<H', e, 60)[0]
    sections = [struct.unpack_from('<IIQQQQIIQQ', e, shoff + i * 64) for i in range(shnum)]
    symbols = {}
    for s in sections:
        if s[1] != 2:
            continue
        st = sections[s[6]]
        names = e[st[4]:st[4] + st[5]]
        for at in range(s[4], s[4] + s[5], s[9]):
            n, info, other, idx, value, size = struct.unpack_from('<IBBHQQ', e, at)
            key = names[n:names.find(b'\0', n)].decode()
            if key:
                symbols[key] = value
    allocated_end = max(s[3] + s[5] for s in sections if s[2] & 2)
    return symbols, allocated_end

# 1. VcsDxe.lpi-research.efi (fail-closed)
subprocess.run([
    'python3', str(shutdown / 'prepare-vcs-lpi-driver.py'),
    '--original', str(drivers / 'VcsDxe/VcsDxe.efi'),
    '--output-dir', str(out / 'vcs'),
    '--fail-closed',
], check=True)

# 2. GLinkDxe.shutdown-only.efi (compiled directly from glink-shutdown-entry.c)
glink_dir = out / 'glink'
glink_dir.mkdir()
gb = bytearray((drivers / 'GLinkDxe/GLinkDxe.efi').read_bytes())
assert len(gb) == 0xf000
(glink_dir / 'channel.ld').write_text('''SECTIONS {
 . = 0xf000; .text : { *(.text*) *(.rodata*) }
 .data : { *(.data*) *(.bss*) . = ALIGN(8); BYTE(0); }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
 gl_contexts = 0xd5c0;
 gl_smem_protocol = 0xd5d0;
 native_register = 0x1564; native_link_poll = 0x183c;
 native_fifo_poll = 0x6078;
 native_open = 0x15d4; native_channel_poll = 0x1874;
 gl_bs = 0xd3a8; gl_config = 0xd5e0; gl_config_count = 0xd5e8;
 gl_protocol = 0xd0c8; gl_protocol_guid = 0xd068;
 gl_core_init = 0x3bc8; gl_smem_init = 0x69c4; gl_native_config = 0x6fa4;
}
''')
subprocess.run(['clang', '--target=aarch64-none-elf', '-ffreestanding', '-fno-builtin',
                '-fno-stack-protector', '-fno-pic', '-O2', '-c',
                str(shutdown / 'glink-shutdown-entry.c'), '-o', str(glink_dir / 'channel.o')], check=True)
subprocess.run(['ld.lld', '-e', 'gl_shutdown_entry', '-T', str(glink_dir / 'channel.ld'),
                str(glink_dir / 'channel.o'), '-o', str(glink_dir / 'channel.elf')], check=True)
subprocess.run(['ld.lld', '-T', str(glink_dir / 'channel.ld'),
                str(glink_dir / 'channel.o'), '--oformat=binary', '-o', str(glink_dir / 'channel.bin')], check=True)
gsyms, gend = read_elf_symbols(glink_dir / 'channel.elf')
for at, target, expected, opcode in [
    (0x1438, 'gl_shutdown_entry', 'ff0301d1', 0x14000000),
    (0x6a44, 'gl_lpass_config', '58010094', 0x94000000),
    (0x603c, 'gl_observe_receive_lookup', '00013fd6', 0x94000000),
]:
    assert gb[at:at + 4].hex() == expected
    delta = gsyms[target] - at
    assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27)
    gb[at:at + 4] = struct.pack('<I', opcode | ((delta // 4) & 0x3ffffff))
for slot, target, old in [
    (1, 'gl_observe_register', 0x1564),
    (3, 'gl_observe_open', 0x15d4),
    (15, 'gl_observe_link_poll', 0x183c),
    (16, 'gl_observe_channel_poll', 0x1874),
]:
    at = 0xd0c8 + slot * 8
    assert struct.unpack_from('<Q', gb, at)[0] == old
    struct.pack_into('<Q', gb, at, gsyms[target])
pe = struct.unpack_from('<I', gb, 60)[0]
opt = pe + 24
n = struct.unpack_from('<H', gb, pe + 6)[0]
header = opt + struct.unpack_from('<H', gb, pe + 20)[0] + n * 40
assert n == 3 and header == 0xfd8 and not any(gb[header:header + 40])
gpayload = (glink_dir / 'channel.bin').read_bytes()
gsize = (gend - 0xf000 + 4095) & ~4095
assert len(gpayload) <= gsize
gb.extend(gpayload + bytes(gsize - len(gpayload)))
struct.pack_into('<8sIIIIIIHHI', gb, header, b'.pad2gl\0', gsize, 0xf000, gsize, 0xf000, 0, 0, 0, 0, 0xe0000060)
struct.pack_into('<H', gb, pe + 6, n + 1)
struct.pack_into('<I', gb, opt + 56, len(gb))
struct.pack_into('<I', gb, opt + 4, struct.unpack_from('<I', gb, opt + 4)[0] + gsize)
struct.pack_into('<I', gb, opt + 64, 0)
(glink_dir / 'GLinkDxe.shutdown-only.efi').write_bytes(gb)
(glink_dir / 'manifest.json').write_text(json.dumps({
    'outputSHA256': hashlib.sha256(gb).hexdigest(),
    'symbols': gsyms,
    'imageBytes': len(gb),
}, indent=2) + '\n')

# 3a. PmicGlinkDxe notification gate
notify_dir = out / 'pmic-notify'
subprocess.run([
    'python3', str(shutdown / 'build-notification-driver.py'),
    '--binary', str(drivers / 'PmicGlinkDxe/PmicGlinkDxe.efi'),
    '--output-dir', str(notify_dir),
], check=True)
nm = json.loads((notify_dir / 'manifest.json').read_text())
pmic = bytearray((notify_dir / 'PmicGlinkDxe.shutdown-test.efi').read_bytes())
assert len(pmic) == 0xe000, f'unexpected pmic-notify size: {hex(len(pmic))}'
assert nm['symbols']['shutdown_notify'] == 0xd008, f'unexpected shutdown_notify: {hex(nm["symbols"]["shutdown_notify"])}'

# 3b. Apply the 11 finite channel-wait patches directly (no rebase-channel-notification.py)
for at, expected in [
    (0x22c4, 0x390023e8), (0x2344, 0x394023e8), (0x23c0, 0x394023e8),
    (0x23c8, 0x390023e8), (0x23d8, 0x394023e2),
]:
    word = struct.unpack_from('<I', pmic, at)[0]
    assert word == expected
    struct.pack_into('<I', pmic, at, (word & ~(4095 << 10)) | (2 << 10) | (1 << 31))
for at, expected in [
    (0x2460, 0x381e83a8), (0x25a0, 0x385e83a8), (0x262c, 0x385e83a8), (0x2634, 0x381e83a8),
]:
    word = struct.unpack_from('<I', pmic, at)[0]
    assert word == expected
    struct.pack_into('<I', pmic, at, word | (1 << 31))
for at, old, new in [(0x234c, 0x23f8, 0x2410), (0x25a8, 0x263c, 0x2654)]:
    word = struct.unpack_from('<I', pmic, at)[0]
    assert (word & 0xff000010) == 0x54000000 and at + (((word >> 5) & 0x7ffff) * 4) == old
    struct.pack_into('<I', pmic, at, (word & ~(0x7ffff << 5)) | (((new - at) // 4) << 5))

# 3c. Append USB power gate (gate r6) at 0xe000
power_dir = out / 'pmic-power'
power_dir.mkdir()
old_rx = nm['symbols']['observe_rx']
assert struct.unpack_from('<I', pmic, 0x26b0)[0] == 0x14000000 | (((old_rx - 0x26b0) // 4) & 0x3ffffff)
(power_dir / 'power.ld').write_text(f'''SECTIONS {{
 . = 0xe000; .text : {{ *(.text*) *(.rodata*) }}
 .data : {{ *(.data*) *(.bss*) . = ALIGN(8); BYTE(0); }}
 /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
 previous_rx = {old_rx}; native_rx_done = 0x2080;
 link_up = 0xb270; channel_up = 0xb271; tx_done = 0xb272;
 transport = 0xb260; channel = 0xb268; boot_services = 0xb6e8;
}}
''')
obj = power_dir / 'power.o'
elf = power_dir / 'power.elf'
raw = power_dir / 'power.bin'
subprocess.run(['clang', '--target=aarch64-none-elf', '-Wall', '-Wextra', '-Werror',
                '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-O2',
                '-I', str(usb), '-c', str(usb / 'usb-power-gate.c'), '-o', str(obj)], check=True)
o = obj.read_bytes()
shoff = struct.unpack_from('<Q', o, 40)[0]
for i in range(struct.unpack_from('<H', o, 60)[0]):
    sh = struct.unpack_from('<IIQQQQIIQQ', o, shoff + i * 64)
    if sh[1] == 4:
        for at in range(sh[4], sh[4] + sh[5], 24):
            assert struct.unpack_from('<Q', o, at + 8)[0] & 0xffffffff not in (257, 258), 'appended gate needs a base relocation'
subprocess.run(['ld.lld', '-e', 'usb_power_request', '-T', str(power_dir / 'power.ld'), str(obj), '-o', str(elf)], check=True)
subprocess.run(['ld.lld', '-T', str(power_dir / 'power.ld'), str(obj), '--oformat=binary', '-o', str(raw)], check=True)
psyms, pend = read_elf_symbols(elf)
padded = (pend - 0xe000 + 4095) & ~4095
payload = raw.read_bytes()
assert len(payload) <= padded
pe = struct.unpack_from('<I', pmic, 60)[0]
opt = pe + 24
assert struct.unpack_from('<H', pmic, pe + 6)[0] == 4
header = opt + struct.unpack_from('<H', pmic, pe + 20)[0] + 3 * 40
name, vs, rva, rs, offset = struct.unpack_from('<8sIIII', pmic, header)
assert name == b'.pad2sd\0' and vs == rs == 4096 and rva == offset == 0xd000
delta = psyms['usb_power_rx'] - 0x26b0
assert delta % 4 == 0 and abs(delta) < (1 << 27)
pmic[0x26b0:0x26b4] = struct.pack('<I', 0x14000000 | ((delta // 4) & 0x3ffffff))
pmic.extend(payload + bytes(padded - len(payload)))
struct.pack_into('<I', pmic, header + 8, vs + padded)
struct.pack_into('<I', pmic, header + 16, rs + padded)
struct.pack_into('<I', pmic, opt + 56, len(pmic))
struct.pack_into('<I', pmic, opt + 4, struct.unpack_from('<I', pmic, opt + 4)[0] + padded)
struct.pack_into('<I', pmic, opt + 64, 0)
assert struct.unpack_from('<Q', pmic, 0xb0b8 + 19 * 8)[0] == 0x1ce0
(power_dir / 'PmicGlinkDxe.usb-power.efi').write_bytes(pmic)
(power_dir / 'manifest.json').write_text(json.dumps({
    'outputSHA256': hashlib.sha256(pmic).hexdigest(),
    'symbols': psyms,
    'shutdownSymbols': {
        'shutdown_notify': nm['symbols']['shutdown_notify'],
        'shutdown_diagnostics': nm['symbols']['shutdown_diagnostics'],
        'shutdown_submit_diagnostics': nm['symbols']['shutdown_submit_diagnostics'],
        'state': nm['symbols']['state'],
    },
    'imageBytes': len(pmic),
    'payloadBytes': len(payload),
}, indent=2) + '\n')

# 4. XhciPciEmulationDxe.dma-bounce.efi
subprocess.run([
    'python3', str(usb / 'build-dma-shim.py'),
    '--input', str(drivers / 'XhciPciEmulationDxe/XhciPciEmulationDxe.efi'),
    '--output', str(out / 'dma-shim'),
], check=True)

# 5. PILProxyDxe.usb-guard.efi
subprocess.run([
    'python3', str(usb / 'build-proxy-guard.py'),
    '--input', str(drivers / 'PILProxyDxe/PILProxyDxe.efi'),
    '--output-dir', str(out / 'proxy-guard'),
], check=True)

print('All 5 Qualcomm DXE shims built cleanly inside Docker.')
"""


def build_shims_in_docker(builder: str, out: Path) -> None:
    print('[uefi] building Qualcomm DXE shims inside Docker...')
    with (out / 'shims.log').open('w') as log:
        run([
            'docker', 'run', '--rm', '--network', 'none',
            '-v', f'{BLOBS_UEFI}:/blobs:ro',
            '-v', f'{MENU}:/menu:ro',
            '-v', f'{out}:/out',
            builder, 'python3', '-c', SHIM_BUILD_SCRIPT,
        ], stdout=log, stderr=subprocess.STDOUT)


def generate_dsp_and_power_headers(out: Path, drivers: Path, session_log: bool) -> dict:
    """Generate Pad2UsbPowerNativeOffsets.h and Pad2DspNativePins.h from freshly built shims."""
    pmic_path = out / 'shims/pmic-power/PmicGlinkDxe.usb-power.efi'
    pmic_meta = json.loads((out / 'shims/pmic-power/manifest.json').read_text())
    proxy_path = out / 'shims/proxy-guard/PILProxyDxe.usb-guard.efi'
    proxy_meta = json.loads((out / 'shims/proxy-guard/manifest.json').read_text())

    pmic_b = pmic_path.read_bytes()
    proxy_b = proxy_path.read_bytes()
    h = []

    h.append(f'#define PAD2_USB_PMIC_IMAGE_BYTES {len(pmic_b)}')
    pmic_syms = {
        'REQUEST': 'usb_power_request',
        'SOURCE': 'usb_power_source',
        'CLOSE': 'usb_power_close',
        'DIAGNOSTICS': 'usb_power_diagnostics',
        'SUBMIT_DIAGNOSTICS': 'usb_power_submit_diagnostics',
    }
    if session_log:
        pmic_syms['EVENTS'] = 'usb_power_events'
    for key, sym in pmic_syms.items():
        val = pmic_meta['symbols'][sym]
        assert 0 < val < len(pmic_b) - 32
        h.append(f'#define PAD2_USB_PMIC_{key}_RVA 0x{val:x}')
    h.append('#define PAD2_USB_PMIC_RX_BRANCH 0x%08x' % struct.unpack_from('<I', pmic_b, 0x26b0)[0])

    s_notify = pmic_meta['shutdownSymbols']['shutdown_notify']
    s_diag = pmic_meta['shutdownSymbols']['shutdown_diagnostics']
    s_submit = pmic_meta['shutdownSymbols']['shutdown_submit_diagnostics']
    assert s_notify == 0xd008
    h.append(f'#define PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA 0x{s_diag:x}')
    h.append('STATIC CONST UINT8 mPad2ShutdownNotifyCode[32]={' + ','.join(str(x) for x in pmic_b[s_notify:s_notify + 32]) + '};')
    h.append('STATIC CONST UINT8 mPad2ShutdownDiagnosticsCode[32]={' + ','.join(str(x) for x in pmic_b[s_diag:s_diag + 32]) + '};')
    h.append(f'#define PAD2_USB_PMIC_SHUTDOWN_SUBMIT_DIAGNOSTICS_RVA 0x{s_submit:x}')
    h.append('STATIC CONST UINT8 mPad2ShutdownSubmitCode[32]={' + ','.join(str(x) for x in pmic_b[s_submit:s_submit + 32]) + '};')

    h.append(f'#define PAD2_USB_PROXY_IMAGE_BYTES {len(proxy_b)}')
    for key, sym in [('ARM', 'usb_proxy_arm'), ('STATUS', 'usb_proxy_status'), ('STOP_BEGIN', 'usb_proxy_stop_begin')]:
        val = proxy_meta['symbols'][sym]
        assert 0 < val < len(proxy_b) - 32
        h.append(f'#define PAD2_USB_PROXY_{key}_RVA 0x{val:x}')
    h.append('STATIC CONST UINT32 mPad2UsbProxyPatches[][2]={' + ','.join(
        '{0x%x,0x%x}' % (int(c['rva'], 16), int.from_bytes(bytes.fromhex(c['after']), 'little'))
        for c in proxy_meta['changes']
    ) + '};')
    h.append('#define PAD2_DSP_STOP_HANDSHAKE 1')

    ss = out / 'storage-sources'
    (ss / 'Pad2UsbPowerNativeOffsets.h').write_text('\n'.join(h) + '\n')

    dsp = []
    for label, rel, offset in [
        ('Smem', 'SmemDxe/SmemDxe.efi', 0x14ac),
        ('Ipc', 'IPCCDxe/IPCCDxe.efi', 0x2574),
        ('GlinkSignal', 'GLinkDxe/GLinkDxe.efi', 0x5128),
    ]:
        b = (drivers / rel).read_bytes()
        dsp.append('STATIC CONST UINT8 mPad2Dsp' + label + 'Code[32]={' + ','.join(str(x) for x in b[offset:offset + 32]) + '};')
        if label == 'Ipc':
            dsp.append('STATIC CONST UINT8 mPad2DspIpcClients[256]={' + ','.join(str(x) for x in b[0x7110:0x7210]) + '};')
    smp = (drivers / 'Smp2pDxe/Smp2pDxe.efi').read_bytes()
    dsp.append('STATIC CONST UINT8 mPad2DspSmpGuidBytes[16]={' + ','.join(str(x) for x in smp[0x8058:0x8068]) + '};')
    (ss / 'Pad2DspNativePins.h').write_text('\n'.join(dsp) + '\n')

    return {
        'pmic': pmic_meta['outputSHA256'],
        'proxy': proxy_meta['outputSHA256'],
    }


def stage_sources(out: Path, drivers: Path, ufs_data: bytes, session_log: bool) -> dict:
    """Populate out/storage-sources/ with all d20 headers and generated arrays."""
    ss = out / 'storage-sources'
    shutil.copytree(MENU / 'storage', ss, ignore=shutil.ignore_patterns('__pycache__', 'Pad2Splash.h'))

    for name in [
        'Pad2ShutdownNotify.h', 'Pad2ShutdownChannel.h',
        'Pad2FirmwarePreflight.h', 'Pad2FirmwareRamFs.h', 'Pad2FirmwareSourceProbe.h',
        'Pad2FirmwareLoad.h', 'Pad2FirmwareLoadPolicy.h',
        'Pad2VcsDeferred.h', 'Pad2VcsRegistry.h', 'Pad2NativeService.h',
        'Pad2OsByte.h', 'Pad2OsBytePolicy.h', 'Pad2OsMemory.h',
        'Pad2FirmwareCombinedPolicy.h', 'Pad2FirmwarePowerOff.h',
    ]:
        shutil.copy2(MENU / 'shutdown' / name, ss / name)

    for name in [
        'Pad2UsbMenu.h', 'Pad2UsbPath.h', 'UsbBootAudit.c', 'Pad2UsbHost.h',
        'isolate-dsp-stop.py', 'Pad2DspIpcRoute.h', 'Pad2DspStop.h', 'Pad2DspStopPolicy.h',
        'Pad2ScmObserver.h', 'Pad2UsbNativeRelease.h', 'Pad2UsbTrace.h', 'Pad2UsbTraceUi.h',
        'Pad2UsbPortSnapshot.h', 'Pad2UsbPortAuditUi.h', 'Pad2UsbPower.h',
        'Pad2UsbPowerSession.h', 'Pad2UsbPlug.h', 'Pad2UsbHostQuiesce.h',
        'Pad2UsbPowerTypes.h', 'Pad2UsbPilStop.h', 'Pad2UsbOsRestore.h',
        'Pad2UsbOsRestorePolicy.h', 'Pad2UsbHandoff.h', 'Pad2UsbShutdown.h',
    ]:
        shutil.copy2(MENU / 'usb' / name, ss / name)

    for name in ['Pad2Payload.h', 'Pad2MenuPolicy.h']:
        shutil.copy2(MENU / name, ss / name)

    # Firmware load defines for d20 USB power path
    fl = ss / 'Pad2FirmwareLoad.h'
    fl.write_text('#define PAD2_OS_BYTE_LOAD 1\n#define PAD2_VCS_CONTINUE_LOAD 1\n#define PAD2_VCS_DEFERRED_PROBE 1\n' + fl.read_text())

    # Embedded headers from Stage 1 & Stage 2
    shutil.copy2(out / 'firmware-source/Pad2FirmwareSourceData.h', ss / 'Pad2FirmwareSourceData.h')
    (out / 'Pad2RestrictedDriver.h').write_text(
        'STATIC CONST UINT8 Pad2RestrictedDriver[] = {\n' + ','.join('0x%02x' % v for v in ufs_data) + '\n};\n'
    )
    vcs_data = (out / 'shims/vcs/VcsDxe.lpi-research.efi').read_bytes()
    (ss / 'Pad2VcsImage.h').write_text('STATIC CONST UINT8 Pad2VcsImage[]={' + ','.join(str(x) for x in vcs_data) + '};\n')

    glink_data = (out / 'shims/glink/GLinkDxe.shutdown-only.efi').read_bytes()
    glink_meta = json.loads((out / 'shims/glink/manifest.json').read_text())
    (ss / 'Pad2ShutdownChannelImage.h').write_text(
        f'#define PAD2_SHUTDOWN_REPORT_RVA {glink_meta["symbols"]["gl_report"]}\n'
        'STATIC CONST UINT8 Pad2ShutdownChannelImage[] = {' + ','.join('0x%02x' % v for v in glink_data) + '};\n'
    )

    # On-demand Qualcomm charger drivers
    charger_lines = []
    for sym, rel in [
        ('Pad2UsbChargerImage', 'QcomChargerDxe/QcomChargerDxeLA.efi'),
        ('Pad2UsbChargerExImage', 'ChargerExDxe/ChargerExDxe.efi'),
    ]:
        blob = (drivers / rel).read_bytes()
        charger_lines.append('STATIC CONST UINT8 ' + sym + '[]={' + ','.join(str(b) for b in blob) + '};')
    (ss / 'Pad2UsbChargerImages.h').write_text('\n'.join(charger_lines) + '\n')

    # Power + DSP native offsets
    shutil.copy2(out / 'shims/pmic-power/PmicGlinkDxe.usb-power.efi', out / 'PmicGlinkDxe.usb-power.efi')
    shutil.copy2(out / 'shims/proxy-guard/PILProxyDxe.usb-guard.efi', out / 'PILProxyDxe.usb-guard.efi')
    power_hashes = generate_dsp_and_power_headers(out, drivers, session_log)
    return {
        'ufs': sha256_bytes(ufs_data),
        'vcs': sha256_bytes(vcs_data),
        'glink': glink_meta['outputSHA256'],
        'dma': json.loads((out / 'shims/dma-shim/manifest.json').read_text())['outputSHA256'],
        **power_hashes,
    }


MU_TWO_PASS_SCRIPT = r'''set -euo pipefail
cd /work/uefi
export SOURCE_DATE_EPOCH=1794398400
export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-

echo "=== Verifying Mu source tree ==="
python3 - <<'CHECK'
import json, hashlib
from pathlib import Path
manifest = json.loads(Path('/menu/mu-sources.json').read_text())
for row in manifest['sources']:
    if '__pycache__' in row['builder']:
        continue
    path = Path('/work/uefi') / row['builder']
    actual = hashlib.sha256(path.read_bytes()).hexdigest()
    assert actual == row['builderSHA256'], f'{path}: {actual} != {row["builderSHA256"]}'
print('All mapped Mu source pins verified.')
CHECK

echo "=== Pass 1: Building 6 standard EDK2 storage & USB modules from Mu ==="
cp Silicon/Silicium/SiliciumPkg/SiliciumPkg.dsc.inc /tmp/SiliciumPkg.dsc.inc.orig
python3 - <<'ADD_MODS'
from pathlib import Path
mods = [
    'MdeModulePkg/Universal/Disk/DiskIoDxe/DiskIoDxe.inf',
    'MdeModulePkg/Universal/Disk/PartitionDxe/PartitionDxe.inf',
    'FatPkg/EnhancedFatDxe/Fat.inf',
    'MdeModulePkg/Bus/Pci/XhciDxe/XhciDxe.inf',
    'MdeModulePkg/Bus/Usb/UsbBusDxe/UsbBusDxe.inf',
    'MdeModulePkg/Bus/Usb/UsbMassStorageDxe/UsbMassStorageDxe.inf',
]
p = Path('Silicon/Silicium/SiliciumPkg/SiliciumPkg.dsc.inc')
s = p.read_text()
to_add = [m for m in mods if m not in s]
i = s.index('[Components')
e = s.index('\n', i) + 1
p.write_text(s[:e] + ''.join('  ' + m + '\n' for m in to_add) + s[e:])
print('Added to SiliciumPkg.dsc.inc for Pass 1:', to_add)
ADD_MODS

python3 /menu/usb/patch-enumeration-trace.py
python3 /menu/usb/patch-xhci-stop-guard.py \
  --source Mu_Basecore/MdeModulePkg/Bus/Pci/XhciDxe/Xhci.c \
  --report /out/xhci-stop-guard.json

rm -rf Build/caihongPkg
/work/venv/bin/python build_uefi.py -d caihong -r RELEASE

python3 - <<'COLLECT_EDK2'
import hashlib, json
from pathlib import Path

a64 = Path('Build/caihongPkg/RELEASE_CLANGPDB/AARCH64')
edk2_out = Path('/out/edk2-drivers')
edk2_out.mkdir(parents=True, exist_ok=True)
meta = {}

# Standard DiskIo / Partition / Fat
std_hdr = []
for sym, fname in [('DiskIo', 'DiskIoDxe.efi'), ('Partition', 'PartitionDxe.efi'), ('Fat', 'Fat.efi')]:
    blob = (a64 / fname).read_bytes()
    (edk2_out / fname).write_bytes(blob)
    meta[sym] = {'bytes': len(blob), 'sha256': hashlib.sha256(blob).hexdigest()}
    std_hdr.append('STATIC CONST UINT8 Pad2' + sym + 'Driver[] = {' + ','.join('0x%02x' % b for b in blob) + '};')
Path('/out/Pad2StandardDrivers.h').write_text('\n'.join(std_hdr) + '\n')

# USB host images (UsbConfigDxe + DMA-shimmed XhciPciEmulationDxe + XhciDxe + UsbBusDxe + UsbMassStorageDxe)
dma_blob = Path('/out/shims/dma-shim/XhciPciEmulationDxe.dma-bounce.efi').read_bytes()
dma_meta = json.loads(Path('/out/shims/dma-shim/manifest.json').read_text())
usb_hdr = [f'#define PAD2_USB_DMA_IMAGE_BYTES {len(dma_blob)}']
for label, sym in [('MAP', 'usb_dma_map'), ('UNMAP', 'usb_dma_unmap'), ('DIAGNOSTICS', 'usb_dma_diagnostics')]:
    usb_hdr.append('#define PAD2_USB_DMA_%s_RVA 0x%x' % (label, dma_meta['symbols'][sym]))

usb_inputs = [
    ('Config', Path('/blobs/QcomPkg/Drivers/UsbConfigDxe/UsbConfigDxe.efi').read_bytes()),
    ('Pci', dma_blob),
]
for sym, fname in [('Xhci', 'XhciDxe.efi'), ('Bus', 'UsbBusDxe.efi'), ('Mass', 'UsbMassStorageDxe.efi')]:
    blob = (a64 / fname).read_bytes()
    (edk2_out / fname).write_bytes(blob)
    meta[sym] = {'bytes': len(blob), 'sha256': hashlib.sha256(blob).hexdigest()}
    usb_inputs.append((sym, blob))

for sym, blob in usb_inputs:
    usb_hdr.append('STATIC CONST UINT8 Pad2Usb' + sym + 'Image[]={' + ','.join(str(b) for b in blob) + '};')
Path('/storage/Pad2UsbHostImages.h').write_text('\n'.join(usb_hdr) + '\n')
(edk2_out / 'manifest.json').write_text(json.dumps(meta, indent=2) + '\n')
print('Extracted 6 standard EDK2 drivers:', {k: v['sha256'][:12] for k, v in meta.items()})
COLLECT_EDK2

# Restore clean Mu tree (only the 2 Bus dirs patched in Pass 1 — preserve basecore-menu.patch!)
mv /tmp/SiliciumPkg.dsc.inc.orig Silicon/Silicium/SiliciumPkg/SiliciumPkg.dsc.inc
git -C Mu_Basecore checkout -- MdeModulePkg/Bus/Pci/XhciDxe MdeModulePkg/Bus/Usb/UsbBusDxe
rm -f Mu_Basecore/MdeModulePkg/Bus/Pci/XhciDxe/Pad2UsbTrace.* \
      Mu_Basecore/MdeModulePkg/Bus/Usb/UsbBusDxe/Pad2UsbTrace.*

echo "=== Pass 2: Building d20 UEFI firmware ==="
python3 - <<'STAGE_D20'
from pathlib import Path
import re
import shutil
import subprocess
import sys

def once(text, old, new):
    assert text.count(old) == 1, f'expected 1 match for {old!r}, got {text.count(old)}'
    return text.replace(old, new)

# 1. Platform DSC (fixes SMBIOS SKU/BoardModel to OPD2403)
shutil.copy2('/menu/caihongPkg/caihong.dsc', 'Platforms/OnePlus/caihongPkg/caihong.dsc')

# 2. Clean canonical d20 C modules (replaces the 6-script patch-*.py chain)
lib = Path('Silicon/Silicium/SiliciumPkg/Library/BootManagerLib')
for name in ['Pad2RamBoot.c', 'Pad2ManagedMenu.h', 'Pad2StorageProbe.h',
             'Pad2PowerActions.h', 'Pad2MenuRender.h']:
    shutil.copy2('/menu/d20/' + name, lib / name)
shutil.copy2(lib / 'Pad2RamBoot.c', '/out/built-Pad2RamBoot.c')
shutil.copy2(lib / 'Pad2ManagedMenu.h', '/out/built-Pad2ManagedMenu.h')
shutil.copy2(lib / 'Pad2StorageProbe.h', '/out/built-Pad2StorageProbe.h')

traces = list(Path('.').rglob('Pad2DxeTrace.h'))
assert traces, 'Pad2DxeTrace.h not found in Mu tree'
for t in traces:
    shutil.copy2('/menu/d20/Pad2DxeTrace.h', t)

markers = list(Path('.').rglob('Pad2Markers.h'))
assert markers, 'Pad2Markers.h not found in Mu tree'
for m in markers:
    shutil.copy2('/menu/d20/Pad2Markers.h', m)

# 3. Supporting storage, USB, firmware, and self-contained SHA-256 headers
#    (uses Pad2Sha256.h directly; no OpensslPkg/BaseCryptLib added to BdsDxe)
shutil.copy2('/out/Pad2RestrictedDriver.h', lib / 'Pad2RestrictedDriver.h')
shutil.copy2('/out/Pad2StandardDrivers.h', lib / 'Pad2StandardDrivers.h')
shutil.copy2('/storage/Pad2Payload.h', Path('Silicon/Silicium/SiliciumPkg/Sec/Pad2Payload.h'))

storage_headers = [
    'Pad2Sha256.h', 'Pad2Payload.h', 'Pad2MenuPolicy.h',
    'Pad2BootDisk.h', 'Pad2StandardStorageProbe.h', 'Pad2Gpt.h', 'Pad2BootStore.h',
    'Pad2LoadOption.h', 'Pad2DeferredStorage.h', 'Pad2LinuxManifest.h',
    'Pad2ReadBoundedFile.h', 'Pad2ExternalLinuxFiles.h', 'Pad2KpocFlag.h',
    'Pad2BootImport.h', 'Pad2BootSelection.h', 'Pad2ShelfIcons.h', 'Pad2RebootReason.h',
    'Pad2UsbMenu.h', 'Pad2UsbPath.h', 'UsbBootAudit.c', 'Pad2UsbHost.h',
    'Pad2UsbHostImages.h', 'Pad2UsbChargerImages.h', 'Pad2NativeService.h',
    'Pad2DspIpcRoute.h', 'Pad2DspStop.h', 'Pad2DspStopPolicy.h', 'Pad2DspNativePins.h',
    'Pad2ScmObserver.h', 'Pad2UsbNativeRelease.h', 'Pad2UsbTrace.h', 'Pad2UsbTraceUi.h',
    'Pad2UsbPortSnapshot.h', 'Pad2UsbPortAuditUi.h', 'Pad2UsbPower.h',
    'Pad2UsbPowerSession.h', 'Pad2UsbPlug.h', 'Pad2UsbHostQuiesce.h',
    'Pad2UsbPowerTypes.h', 'Pad2UsbPowerNativeOffsets.h', 'Pad2UsbPilStop.h',
    'Pad2UsbOsRestore.h', 'Pad2UsbOsRestorePolicy.h', 'Pad2UsbHandoff.h', 'Pad2UsbShutdown.h',
    'Pad2ShutdownChannel.h', 'Pad2ShutdownChannelImage.h',
    'Pad2FirmwarePreflight.h', 'Pad2FirmwareSourceData.h',
    'Pad2FirmwareRamFs.h', 'Pad2FirmwareSourceProbe.h',
    'Pad2FirmwareLoad.h', 'Pad2FirmwareLoadPolicy.h',
    'Pad2VcsDeferred.h', 'Pad2VcsRegistry.h', 'Pad2OsByte.h', 'Pad2OsBytePolicy.h',
    'Pad2OsMemory.h', 'Pad2FirmwareCombinedPolicy.h', 'Pad2FirmwarePowerOff.h', 'Pad2VcsImage.h',
]
for name in storage_headers:
    shutil.copy2('/storage/' + name, lib / name)

# 4. Minimal single-pass Mu-Silicium upstream platform tweaks
# 4a. Top-left console alignment in GraphicsConsole.c
consoles = list(Path('Mu_Basecore').rglob('GraphicsConsole.c'))
assert len(consoles) == 1, consoles
g, n = re.subn(r'(NewModeBuffer\[ValidCount\]\.Delta[XY]\s*=)[^;]+;', r'\1 0;', consoles[0].read_text())
assert n == 6, n
consoles[0].write_text(g)

# 4b. BootShim.S: drop early debug markers (SEC stage-5 blanks once with caches on)
shim = Path('BootShim/BootShim.S')
st = shim.read_text()
a = st.index('_Start:\n  PAD2_MARK 0, 0x00FFFFFF\n')
b = st.index('  /* PAD2_SHIM_HALT_POINT */\n', a)
st = st[:a] + '_Start:\n  /* Pad2 fast start: no early markers or uncached blank; SEC blanks with caches on. */\n' + st[b:]
st = once(st, '  PAD2_MARK 1, 0x0000FFFF\n', '')
shim.write_text(st)

# 4c. Fast start: omit QcomChargerDxe / ChargerExDxe from boot FV (loaded on-demand for USB)
for inc in ('APRIORI.inc', 'DXE.inc'):
    hits = [p for p in Path('.').rglob(inc) if 'caihong' in str(p).lower()]
    assert len(hits) == 1, (inc, hits)
    it = hits[0].read_text()
    for name in ('QcomChargerDxe/QcomChargerDxeLA.inf', 'ChargerExDxe/ChargerExDxe.inf'):
        line = f'  INF Binaries/caihong/QcomPkg/Drivers/{name}\n'
        it = once(it, line, f'  # Pad2 fast start: {name} omitted (loaded on demand for USB)\n')
    hits[0].write_text(it)

# 4d. AArch64 fault register report on framebuffer serial port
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

# 4e. DSP stop isolation
subprocess.run([sys.executable, '/storage/isolate-dsp-stop.py', '--work', '.',
                '--report', '/out/dsp-isolation.json'], check=True)
print(f'Staged clean d20 C modules ({len(traces)} trace, {len(markers)} marker headers) and Mu tweaks.')
STAGE_D20

cp /out/PmicGlinkDxe.usb-power.efi Binaries/caihong/QcomPkg/Drivers/PmicGlinkDxe/PmicGlinkDxe.efi
cp /out/PILProxyDxe.usb-guard.efi Binaries/caihong/QcomPkg/Drivers/PILProxyDxe/PILProxyDxe.efi

rm -rf Build/caihongPkg
/work/venv/bin/python build_uefi.py -d caihong -r RELEASE
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd /out/
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd-bootshim /out/
cp Resources/DTBs/caihong.dtb /out/
echo "=== Pass 2 complete ==="
'''


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stock', type=Path, help='stock 1301 boot.img (default: blobs/unit/stock-boot.img or $PAD2_STOCK_BOOT)')
    p.add_argument('--mu-volume', default=DEFAULT_MU_VOLUME, help=f'Mu-Silicium Docker volume (default: {DEFAULT_MU_VOLUME})')
    p.add_argument('--builder', default=DEFAULT_BUILDER, help=f'Docker builder image (default: {DEFAULT_BUILDER})')
    p.add_argument('--output-dir', type=Path, default=ROOT / 'out/uefi/d20', help='output directory')
    p.add_argument('--force', action='store_true', help='remove existing output directory before building')
    p.add_argument('--session-log', action='store_true', help='enable diagnostic USB session log')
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

    drivers = verify_stock_blobs()
    ensure_builder_image(args.builder)
    ensure_mu_volume(args.mu_volume, args.builder)

    print('[uefi] packing 60 ADSP firmware segments from blobs/firmware/qcom/sm8650/...')
    fw_meta = build_adsp_firmware_bundle(out / 'firmware-source')
    ufs_data = build_integrated_ufs(drivers, out / 'UFSDxe.integrated.efi')
    build_shims_in_docker(args.builder, out)
    shim_hashes = stage_sources(out, drivers, ufs_data, args.session_log)

    # Create disposable work volume and ALWAYS remove it in finally:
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

        print('[uefi] running 2-pass Mu-Silicium build inside Docker...')
        with (out / 'build.log').open('w') as log:
            run([
                'docker', 'run', '--rm', '--network', 'none',
                '-v', f'{work_vol}:/work',
                '-v', f'{MENU}:/menu:ro',
                '-v', f'{MENU / "usb"}:/trace:ro',
                '-v', f'{BLOBS_UEFI}:/blobs:ro',
                '-v', f'{out / "storage-sources"}:/storage',
                '-v', f'{out}:/out',
                args.builder, 'bash', '-lc', MU_TWO_PASS_SCRIPT,
            ], stdout=log, stderr=subprocess.STDOUT)
    finally:
        if not args.keep_work_volume:
            subprocess.run(['docker', 'volume', 'rm', '-f', work_vol],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    print('[uefi] packaging Android boot v4 + compact PAD2EFI3 + AVB image...')
    container = out / 'container.img'
    with (out / 'container.log').open('w') as log:
        run([
            sys.executable, str(MENU / 'storage/make-container.py'),
            '--stock', str(stock.resolve()),
            '--dtb', str(out / 'caihong.dtb'),
            '--firmware-shim', str(out / 'SILICIUM_UEFI.fd-bootshim'),
            '--output', str(container),
        ], stdout=log, stderr=subprocess.STDOUT)

    out_name = 'pad2-uefi-d20-sessionlog-avb.img' if args.session_log else 'pad2-uefi-d20-avb.img'
    with (out / 'packaging.log').open('w') as log:
        run([
            sys.executable, str(MENU / 'storage/prepare-external-image.py'),
            '--container', '--compact-payload',
            '--baseline', str(container),
            '--firmware-shim', str(out / 'SILICIUM_UEFI.fd-bootshim'),
            '--firmware-bundle', str((out / 'firmware-source/firmware.bin').resolve()),
            '--output-dir', str(out / 'candidate'),
            '--output-name', out_name,
            '--variant-note', 'OnePlus Pad 2 UEFI d20 (clean source build)',
        ], stdout=log, stderr=subprocess.STDOUT)

    candidate_img = out / 'candidate' / out_name
    img_sha = sha256_bytes(candidate_img.read_bytes())
    edk2_meta = json.loads((out / 'edk2-drivers/manifest.json').read_text())
    summary = {
        'image': str(candidate_img),
        'imageBytes': candidate_img.stat().st_size,
        'imageSHA256': img_sha,
        'firmwareShimSHA256': sha256_bytes((out / 'SILICIUM_UEFI.fd-bootshim').read_bytes()),
        'adspBundle': fw_meta,
        'shims': shim_hashes,
        'edk2Drivers': edk2_meta,
        'muVolume': args.mu_volume,
        'builder': args.builder,
        'sessionLog': args.session_log,
    }
    (out / 'build-manifest.json').write_text(json.dumps(summary, indent=2) + '\n')
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    main()
