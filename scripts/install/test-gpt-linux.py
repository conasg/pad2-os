#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline host unit tests for scripts/install/gpt-linux.py + managed-entries.py."""
import json
import subprocess
import struct
import sys
import tempfile
import uuid
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GPT_TOOL = ROOT / "scripts/install/gpt-linux.py"
MANAGED_TOOL = ROOT / "uefi/boot/managed-entries.py"
S = 4096
PRIMARY_LBAS = 6
BACKUP_LBAS = 5
ANDROID_DATA_TYPE = uuid.UUID("1b81e7e6-f50d-419b-a739-2a3bed8f0284")
MISC_TYPE = uuid.UUID("82acc91f-357c-4a68-9c8f-689e1b1a23a1")


def crc32(b: bytes) -> int:
    return zlib.crc32(b) & 0xFFFFFFFF


def make_synthetic_gpt(total_gib: int, num_entries: int = 32):
    """Build a valid synthetic 4 KiB-sector sda GPT matching OnePlus Pad 2 layout."""
    total_lbas = (total_gib * 2**30) // S
    alt = total_lbas - 1
    first = PRIMARY_LBAS
    last = alt - BACKUP_LBAS
    bent_lba = alt - (BACKUP_LBAS - 1)
    disk_guid = uuid.uuid4()

    ents = bytearray(num_entries * 128)
    # Put a small `misc` partition + `userdata` filling up to `last`
    misc_first, misc_last = first, first + 255
    ud_first, ud_last = misc_last + 1, last

    def put(idx, ptype, name, a, b):
        e = ptype.bytes_le + uuid.uuid4().bytes_le + struct.pack("<QQQ", a, b, 0)
        e += name.encode("utf-16le").ljust(72, b"\0")
        ents[idx * 128:(idx + 1) * 128] = e

    put(0, MISC_TYPE, "misc", misc_first, misc_last)
    put(1, ANDROID_DATA_TYPE, "userdata", ud_first, ud_last)

    ecrc = crc32(bytes(ents))

    def build_hdr(cur_lba, alt_lba, ent_lba):
        h = bytearray(92)
        struct.pack_into("<8sIIIIQQQQ16sQIII", h, 0,
                         b"EFI PART", 0x00010000, 92, 0, 0,
                         cur_lba, alt_lba, first, last,
                         disk_guid.bytes_le, ent_lba, num_entries, 128, ecrc)
        struct.pack_into("<I", h, 16, crc32(bytes(h)))
        return bytes(h).ljust(S, b"\0")

    primary = bytearray(PRIMARY_LBAS * S)
    primary[S:2 * S] = build_hdr(1, alt, 2)
    primary[2 * S:2 * S + len(ents)] = ents

    backup = bytearray(BACKUP_LBAS * S)
    backup[0:len(ents)] = ents
    backup[-S:] = build_hdr(alt, 1, bent_lba)
    return bytes(primary), bytes(backup)


def run_tool(*args, expect_ok=True):
    r = subprocess.run([sys.executable, str(GPT_TOOL), *map(str, args)],
                       capture_output=True, text=True)
    if expect_ok and r.returncode != 0:
        raise AssertionError(f"expected success, got rc={r.returncode}:\n{r.stdout}\n{r.stderr}")
    if not expect_ok and r.returncode == 0:
        raise AssertionError(f"expected failure, got rc=0:\n{r.stdout}")
    return r


def test_sku_sizes_and_esp_layout():
    for gib, n_entries, linux_gib in ((128, 32, 32), (256, 32, 64), (512, 128, 128)):
        with tempfile.TemporaryDirectory() as td:
            td = Path(td)
            p_raw, b_raw = make_synthetic_gpt(gib, n_entries)
            p_path, b_path = td / "p.img", td / "b.img"
            p_path.write_bytes(p_raw)
            b_path.write_bytes(b_raw)

            r = run_tool("check", p_path, b_path)
            assert "OK: CRCs valid" in r.stdout

            out_dir = td / "out"
            run_tool("make", p_path, b_path, "--gib", linux_gib, "--esp-mib", 512, "-o", out_dir)

            new_p = out_dir / "sda-gpt-primary-new.img"
            new_b = out_dir / "sda-gpt-backup-new.img"
            layout_path = out_dir / "esp-layout.json"
            assert new_p.exists() and new_b.exists() and layout_path.exists()

            r2 = run_tool("check", new_p, new_b)
            assert "`linux` and `esp` partitions present" in r2.stdout

            # Re-running make on already partitioned GPT must fail cleanly
            run_tool("make", new_p, new_b, "--gib", 16, "-o", td / "out2", expect_ok=False)

            layout = json.loads(layout_path.read_text())
            assert layout["sector_size"] == 4096
            assert layout["linux"]["start"] % 256 == 0
            assert layout["esp"]["start"] % 256 == 0
            assert layout["esp"]["size"] * 4096 >= 512 * 1024 * 1024
            assert layout["userdata"]["start"] + layout["userdata"]["size"] == layout["linux"]["start"]
            assert layout["linux"]["start"] + layout["linux"]["size"] == layout["esp"]["start"]

            # Verify esp-layout.json feeds cleanly into uefi/boot/managed-entries.py
            e = layout["esp"]
            cfg = td / "entries.json"
            cfg.write_text(json.dumps({
                "timeout": 5,
                "entries": [
                    {
                        "number": 1,
                        "label": "Debian",
                        "kind": "efi",
                        "partition": e["partition"],
                        "start": e["start"],
                        "size": e["size"],
                        "guid": e["guid"],
                        "path": "\\EFI\\Linux\\pad2-debian-test.efi",
                    },
                    {"number": 0, "label": "Android", "kind": "android"},
                ],
            }))
            boot0 = td / "BOOT0.BIN"
            subprocess.run([sys.executable, str(MANAGED_TOOL), "--config", str(cfg),
                            "--generation", "1", "--output", str(boot0)], check=True)
            assert boot0.stat().st_size == 65536


def test_legacy_linux_only_and_guards():
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        p_raw, b_raw = make_synthetic_gpt(128, 32)
        p_path, b_path = td / "p.img", td / "b.img"
        p_path.write_bytes(p_raw)
        b_path.write_bytes(b_raw)

        # --esp-mib 0 omits ESP
        out0 = td / "out0"
        run_tool("make", p_path, b_path, "--gib", 32, "--esp-mib", 0, "-o", out0)
        r = run_tool("check", out0 / "sda-gpt-primary-new.img", out0 / "sda-gpt-backup-new.img")
        assert "(no ESP)" in r.stdout

        # Reject ESP smaller than FAT32 4K-sector minimum (< 260 MiB)
        r = run_tool("make", p_path, b_path, "--gib", 32, "--esp-mib", 128, "-o", td / "bad_esp", expect_ok=False)
        assert "65525" in r.stderr

        # Reject shrinking userdata below 16 GiB
        r = run_tool("make", p_path, b_path, "--gib", 120, "--esp-mib", 512, "-o", td / "bad_ud", expect_ok=False)
        assert "less than 16 GiB" in r.stderr

        # Reject corrupted header CRC (flip a byte in Disk GUID at offset 56)
        bad_p = bytearray(p_raw)
        bad_p[S + 56] ^= 0xFF
        bad_p_path = td / "bad_p.img"
        bad_p_path.write_bytes(bytes(bad_p))
        r = run_tool("check", bad_p_path, b_path, expect_ok=False)
        assert "CRC mismatch" in r.stderr, r.stderr

        # Reject mismatched primary/backup usable LBA
        bad_m = bytearray(p_raw)
        bad_m[S + 40] ^= 0xFF
        bad_m_path = td / "bad_m.img"
        bad_m_path.write_bytes(bytes(bad_m))
        r = run_tool("check", bad_m_path, b_path, expect_ok=False)
        assert "does not mirror" in r.stderr, r.stderr


def main():
    test_sku_sizes_and_esp_layout()
    test_legacy_linux_only_and_guards()
    print("test-gpt-linux: PASS (128/256/512 GiB SKUs, 32/128 entries, esp-layout + managed-entries, guards)")


if __name__ == "__main__":
    main()
