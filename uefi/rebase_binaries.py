#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Rebase uefi-caihong's Binaries/caihong tree onto drivers extracted from an
OPD2403EEA `uefi` image, and re-apply its nine driver patches by context.

    rebase_binaries.py UEFI_CAIHONG_BINARIES EEA_EXTRACT_DIR OUT_BINARIES

- Every .efi/.depex in the uefi-caihong tree is replaced by the EEA driver of
  the same UI name (uefi-caihong renamed a few; see RENAME).
- RawFiles are replaced by the EEA raw sections of the same name.
- Each patch is located by the bytes around it in the OPD2404 driver. A patch
  is applied only if the surrounding context matches exactly once in the EEA
  driver and the original bytes are there; otherwise the tool stops.
Writes OUT_BINARIES/rebase-report.txt.
"""
import hashlib
import os
import shutil
import sys

RENAME = {
    "ChipInfoDxe": "ChipInfo", "DALSYSDxe": "DALSys", "HALIOMMUDxe": "HALIOMMU",
    "HWIODxe": "HWIODxeDriver", "I2CDxe": "I2C", "PlatformInfoDxe": "PlatformInfoDxeDriver",
    "PmicDxeLa": "PmicDxe", "SPIDxe": "SPI", "SPMIDxe": "SPMI", "TLMMDxe": "DALTLMM",
    "XhciPciEmulationDxe": "XhciPciEmulation", "GLinkDxe": "GlinkDxe",
}

# Same table as uefi-caihong tools/apply_binary_patches.py (offsets are in the OPD2404 drivers).
PATCHES = [
    ("QcomPkg/Drivers/VcsDxe/VcsDxe", [(0x1000, "1f0000f1c0050054", "000080d2c0035fd6", "entry stub (panel-off culprit)")]),
    ("QcomPkg/Drivers/RscDxe/RscDxe", [(0x1000, "1f0000f1c0050054", "000080d2c0035fd6", "entry stub")]),
    ("QcomPkg/Drivers/ClockDxe/ClockDxe", [(0x7EF8, "dc090094", "e0031f2a", "skip DCDDisableDependencies #2"),
                                           (0xA810, "96ffff97", "e0031f2a", "skip DCDDisableDependencies")]),
    ("QcomPkg/Drivers/SPMIDxe/SPMIDxe", [(0x154C, "400500b4fd7bbaa9", "e0031f2ac0035fd6", "SPMI handle fn -> return 0")]),
    ("QcomPkg/Drivers/PmicDxe/PmicDxeLa", [(0x8AA0, "fd7bbea9f30b00f9", "e0031f2ac0035fd6", "SPMI-fail fn -> SUCCESS"),
                                           (0x22B84, "fd7bbfa9fd030091", "e0031f2ac0035fd6", "dead-battery check -> SUCCESS")]),
    ("QcomPkg/Drivers/UFSDxe/UFSDxe", [(0xA468, "4505009480fdff35", "210080528f050094", "UFS Sleep -> Wakeup")]),
    ("QcomPkg/Drivers/ButtonsDxe/ButtonsDxe", [(0x3E70, "4820", "a801", "power key -> ENTER"),
                                              (0x3E74, "d6", "ed", "power key -> ENTER (pair)")]),
    ("QcomPkg/Drivers/UsbConfigDxe/UsbConfigDxe", [(0x561C, "a801", "0d00", "EBS: keep USB"),
                                                   (0x561F, "34", "14", "EBS: keep USB (pair)")]),
    ("QcomPkg/Drivers/UsbMsdDxe/UsbMsdDxe", [(0x3FF1, "10", "00", "non-removable")]),
]

WINDOWS = [(48, 48), (32, 32), (24, 24), (16, 16), (24, 8), (8, 24), (12, 12)]


def locate(old, new, off, orig):
    """Find the EEA offset for a patch at `off` in `old` (OPD2404) by unique context."""
    n = len(orig)
    if old[off:off + n] != orig:
        raise SystemExit(f"OPD2404 driver does not hold the expected bytes at {off:#x}")
    for before, after in WINDOWS:
        lo, hi = max(0, off - before), min(len(old), off + n + after)
        ctx = old[lo:hi]
        hits, start = [], 0
        while True:
            i = new.find(ctx, start)
            if i < 0:
                break
            hits.append(i + (off - lo))
            start = i + 1
        if len(hits) == 1 and new[hits[0]:hits[0] + n] == orig:
            return hits[0], f"context -{before}/+{after}"
        if len(hits) > 1:
            continue
    return None, "no unique context match"


def main():
    src, eea, out = sys.argv[1], sys.argv[2], sys.argv[3]
    if os.path.exists(out):
        raise SystemExit(f"{out} exists; choose a new directory")
    shutil.copytree(src, out, ignore=shutil.ignore_patterns("*.patched.efi"))
    report = []
    for root, _, files in os.walk(out):
        for f in sorted(files):
            p = os.path.join(root, f)
            base, ext = os.path.splitext(f)
            if ext in (".efi", ".depex"):
                e = os.path.join(eea, RENAME.get(base, base) + ext)
                if not os.path.exists(e):
                    if ext == ".depex":
                        report.append(f"keep   {os.path.relpath(p, out)} (no EEA depex)")
                        continue
                    raise SystemExit(f"no EEA driver for {base}")
                same = open(p, "rb").read() == open(e, "rb").read()
                shutil.copyfile(e, p)
                report.append(f"{'same ' if same else 'EEA  '}  {os.path.relpath(p, out)}")
            elif os.path.basename(root) == "RawFiles":
                e = os.path.join(eea, "raw", f)
                if os.path.exists(e):
                    same = open(p, "rb").read() == open(e, "rb").read()
                    shutil.copyfile(e, p)
                    report.append(f"{'same ' if same else 'EEA  '}  {os.path.relpath(p, out)}")
                else:
                    report.append(f"keep   {os.path.relpath(p, out)} (not in EEA image)")

    old_root = src
    for rel, spots in PATCHES:
        old = open(os.path.join(old_root, rel + ".efi"), "rb").read()
        pristine = open(os.path.join(out, rel + ".efi"), "rb").read()
        new = bytearray(pristine)
        placed = []
        for off, orig, repl, why in spots:          # locate everything first, on unpatched bytes
            o, how = locate(old, pristine, off, bytes.fromhex(orig))
            if o is None:
                raise SystemExit(f"cannot place patch {rel}@{off:#x} ({why}): {how}")
            placed.append((off, o, repl, how, why))
        for off, o, repl, how, why in placed:
            new[o:o + len(bytes.fromhex(repl))] = bytes.fromhex(repl)
            report.append(f"patch  {rel} OPD2404 {off:#x} -> EEA {o:#x} ({how}): {why}")
        open(os.path.join(out, rel + ".patched.efi"), "wb").write(new)
        report.append(f"         {rel}.patched.efi sha256 {hashlib.sha256(new).hexdigest()}")
    with open(os.path.join(out, "rebase-report.txt"), "w") as f:
        f.write("\n".join(report) + "\n")
    print("\n".join(r for r in report if not r.startswith("same")))


if __name__ == "__main__":
    main()
