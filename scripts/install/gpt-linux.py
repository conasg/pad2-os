#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Plan dual-boot Linux + ESP partitions on UFS LUN 0 (sda) offline.

Shrinks `userdata` on sda and appends `linux` (Linux filesystem) plus an
optional `esp` (EFI System Partition, default 512 MiB) at the end of the disk.
Nothing here talks to the tablet; the dd commands are only printed.

  gpt-linux.py check PRIMARY BACKUP
      Validate a dump of sda's GPT (PRIMARY = LBA 0-5, BACKUP = the last 5 LBAs).
  gpt-linux.py make PRIMARY BACKUP --gib N [--esp-mib 512] -o DIR
      Write DIR/sda-gpt-primary-new.img, DIR/sda-gpt-backup-new.img, and (when
      --esp-mib > 0) DIR/esp-layout.json. Identical to the input except
      userdata's last LBA, the new 1 MiB-aligned `linux` (and `esp`) entries,
      and the four CRC32 checksums. Prints the exact dd commands to write them,
      read them back, and restore the original GPT.

The layout this expects (checked strictly, else it refuses): 4096-byte sectors,
entries at LBA 2, `userdata` is the last partition and ends at the last usable
LBA, enough free entry slots, at least 16 GiB left for `userdata`, and no
partition already named `linux` or `esp` (or typed as an EFI System Partition).
"""
import argparse
import hashlib
import json
import os
import struct
import sys
import uuid
import zlib

S = 4096
ALIGN_LBAS = (1024 * 1024) // S  # 1 MiB = 256 x 4 KiB sectors
MIN_USERDATA_GIB = 16
MIN_ESP_MIB = 260                # FAT32 with 4 KiB sectors needs >= 65525 clusters (~256 MiB)
LINUX_FS = uuid.UUID("0fc63daf-8483-4772-8e79-3d69d8477de4")
ESP_TYPE = uuid.UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b")
PRIMARY_LBAS = 6
BACKUP_LBAS = 5


def die(msg):
    sys.exit(f"gpt-linux: {msg}")


def crc(b):
    return zlib.crc32(b) & 0xFFFFFFFF


class Gpt:
    def __init__(self, primary, backup):
        if len(primary) != PRIMARY_LBAS * S or len(backup) != BACKUP_LBAS * S:
            die(f"dump sizes must be {PRIMARY_LBAS * S} and {BACKUP_LBAS * S} bytes")
        self.p, self.b = bytearray(primary), bytearray(backup)
        h = self.p[S:2 * S]
        if h[:8] != b"EFI PART":
            die("no GPT header at LBA 1 (sector size not 4096?)")
        (self.hsize,) = struct.unpack_from("<I", h, 12)
        if not 92 <= self.hsize <= S:
            die(f"unexpected GPT header size {self.hsize}")
        self.cur, self.alt, self.first, self.last = struct.unpack_from("<QQQQ", h, 24)
        self.ent_lba, self.n, self.esz = struct.unpack_from("<QII", h, 72)
        max_ent_bytes = (BACKUP_LBAS - 1) * S
        if self.cur != 1 or self.ent_lba != 2 or self.esz != 128 or self.n * self.esz > max_ent_bytes:
            die(f"unexpected primary header (cur {self.cur}, entries at {self.ent_lba}, "
                f"{self.n} x {self.esz})")
        hb = self.b[-S:]
        if hb[:8] != b"EFI PART":
            die("no backup GPT header in the last LBA of BACKUP")
        bcur, balt, bfirst, blast = struct.unpack_from("<QQQQ", hb, 24)
        (self.bent_lba,) = struct.unpack_from("<Q", hb, 72)
        if (bcur, balt, bfirst, blast) != (self.alt, 1, self.first, self.last):
            die("backup header does not mirror the primary")
        if self.bent_lba != self.alt - (BACKUP_LBAS - 1):
            die(f"backup entries at {self.bent_lba}, expected {self.alt - (BACKUP_LBAS - 1)}")
        self.check_crcs()
        if self.entries(self.p) != self.entries(self.b):
            die("primary and backup partition entries differ")

    def entries(self, buf):
        off = self.ent_lba * S if buf is self.p else 0
        return bytes(buf[off:off + self.n * self.esz])

    def check_crcs(self):
        for name, buf, hoff in (("primary", self.p, S), ("backup", self.b, len(self.b) - S)):
            h = bytearray(buf[hoff:hoff + self.hsize])
            want = struct.unpack_from("<I", h, 16)[0]
            h[16:20] = bytes(4)
            if crc(bytes(h)) != want:
                die(f"{name} header CRC mismatch")
            if crc(self.entries(buf)) != struct.unpack_from("<I", buf, hoff + 88)[0]:
                die(f"{name} entries CRC mismatch")

    def parts(self):
        out = []
        ents = self.entries(self.p)
        for i in range(self.n):
            e = ents[i * self.esz:(i + 1) * self.esz]
            if not any(e[:16]):
                continue
            first, last, attr = struct.unpack_from("<QQQ", e, 32)
            out.append({
                "index": i,
                "name": e[56:128].decode("utf-16le").rstrip("\0"),
                "type": uuid.UUID(bytes_le=e[:16]),
                "guid": uuid.UUID(bytes_le=e[16:32]),
                "first": first,
                "last": last,
                "attr": attr,
            })
        return out

    def show(self):
        print(f"sda: {self.alt + 1} sectors of {S} bytes ({(self.alt + 1) * S / 2**30:.2f} GiB), "
              f"usable {self.first}-{self.last}, {self.n} entry slots")
        for q in self.parts():
            print(f"  {q['index'] + 1:2} {q['name']:<18}{q['first']:>10}{q['last']:>10}"
                  f"{(q['last'] - q['first'] + 1) * S / 2**30:10.3f} GiB  type {q['type']}")

    def validate_layout(self, need_slots=2):
        ps = self.parts()
        names = [q["name"] for q in ps]
        if "linux" in names:
            die("a partition named `linux` already exists")
        if "esp" in names or any(q["type"] == ESP_TYPE for q in ps):
            die("an EFI System Partition (`esp`) already exists")
        ud = [q for q in ps if q["name"] == "userdata"]
        if len(ud) != 1:
            die("no single userdata partition")
        ud = ud[0]
        if max(q["last"] for q in ps) != ud["last"] or ud["last"] != self.last:
            die("userdata is not the last partition ending at the last usable LBA")
        if self.n - len(ps) < need_slots:
            die(f"need {need_slots} free entry slots, only {self.n - len(ps)} available")
        return ud

    def finish(self, ents):
        """Store new entries in both copies and refresh all CRCs."""
        ecrc = crc(ents)
        self.p[self.ent_lba * S:self.ent_lba * S + len(ents)] = ents
        self.b[0:len(ents)] = ents
        for buf, hoff in ((self.p, S), (self.b, len(self.b) - S)):
            struct.pack_into("<I", buf, hoff + 88, ecrc)
            struct.pack_into("<I", buf, hoff + 16, 0)
            struct.pack_into("<I", buf, hoff + 16, crc(bytes(buf[hoff:hoff + self.hsize])))


def pack_entry(part_type, part_guid, first, last, name):
    encoded_name = name.encode("utf-16le")
    if len(encoded_name) > 72:
        die(f"partition name too long: {name}")
    return part_type.bytes_le + part_guid.bytes_le + struct.pack("<QQQ", first, last, 0) + encoded_name.ljust(72, b"\0")


def load(a):
    return Gpt(open(a.primary, "rb").read(), open(a.backup, "rb").read())


def cmd_check(a):
    g = load(a)
    g.show()
    ps = g.parts()
    has_linux = any(q["name"] == "linux" for q in ps)
    has_esp = any(q["type"] == ESP_TYPE for q in ps)
    if has_linux and has_esp:
        print("OK: CRCs valid, primary and backup agree; `linux` and `esp` partitions present.")
        return
    if has_linux:
        print("OK: CRCs valid, primary and backup agree; `linux` partition present (no ESP).")
        return
    ud = g.validate_layout(need_slots=2)
    print(f"OK: CRCs valid, primary and backup agree, userdata ({ud['index'] + 1}) is last "
          f"and ends at the last usable LBA; {g.n - len(ps)} free entry slots.")


def cmd_make(a):
    if a.gib < 8:
        die("--gib must be at least 8 GiB for a Debian GNOME rootfs")
    if a.esp_mib != 0 and a.esp_mib < MIN_ESP_MIB:
        die(f"--esp-mib must be 0 or at least {MIN_ESP_MIB} MiB (FAT32 on 4 KiB UFS sectors requires >= 65525 clusters)")

    g = load(a)
    need_slots = 2 if a.esp_mib > 0 else 1
    ud = g.validate_layout(need_slots=need_slots)

    linux_lbas = (a.gib * 2**30) // S
    if a.esp_mib > 0:
        esp_lbas = (a.esp_mib * 2**20) // S
        esp_start = ((g.last + 1 - esp_lbas) // ALIGN_LBAS) * ALIGN_LBAS
        esp_last = g.last
        linux_last = esp_start - 1
        linux_start = ((esp_start - linux_lbas) // ALIGN_LBAS) * ALIGN_LBAS
    else:
        esp_start = esp_last = None
        linux_last = g.last
        linux_start = ((g.last + 1 - linux_lbas) // ALIGN_LBAS) * ALIGN_LBAS

    if linux_start <= ud["first"] + (MIN_USERDATA_GIB * 2**30) // S:
        die(f"userdata would be left with less than {MIN_USERDATA_GIB} GiB")

    ents = bytearray(g.entries(g.p))
    # Shrink userdata to end immediately before `linux`
    struct.pack_into("<Q", ents, ud["index"] * g.esz + 40, linux_start - 1)

    free_slots = [i for i in range(g.n) if not any(ents[i * g.esz:i * g.esz + 16])]
    linux_slot = free_slots[0]
    linux_guid = uuid.UUID(a.guid) if a.guid else uuid.uuid4()
    ents[linux_slot * g.esz:(linux_slot + 1) * g.esz] = pack_entry(
        LINUX_FS, linux_guid, linux_start, linux_last, "linux"
    )

    esp_slot = esp_guid = None
    if a.esp_mib > 0:
        esp_slot = free_slots[1]
        esp_guid = uuid.UUID(a.esp_guid) if a.esp_guid else uuid.uuid4()
        ents[esp_slot * g.esz:(esp_slot + 1) * g.esz] = pack_entry(
            ESP_TYPE, esp_guid, esp_start, esp_last, "esp"
        )

    g.finish(bytes(ents))
    new = Gpt(bytes(g.p), bytes(g.b))  # re-parse: strict CRCs and mirror checks

    os.makedirs(a.output, exist_ok=True)
    pp = os.path.join(a.output, "sda-gpt-primary-new.img")
    bp = os.path.join(a.output, "sda-gpt-backup-new.img")
    open(pp, "wb").write(new.p)
    open(bp, "wb").write(new.b)

    layout = {
        "sector_size": S,
        "disk_sectors": g.alt + 1,
        "userdata": {
            "partition": ud["index"] + 1,
            "start": ud["first"],
            "size": linux_start - ud["first"],
        },
        "linux": {
            "partition": linux_slot + 1,
            "start": linux_start,
            "size": linux_last - linux_start + 1,
            "guid": str(linux_guid),
        },
    }
    if a.esp_mib > 0:
        layout["esp"] = {
            "partition": esp_slot + 1,
            "start": esp_start,
            "size": esp_last - esp_start + 1,
            "guid": str(esp_guid),
        }
    lp = os.path.join(a.output, "esp-layout.json")
    open(lp, "w").write(json.dumps(layout, indent=2) + "\n")

    new.show()
    old_p = open(a.primary, "rb").read()
    changed = [i for i in range(len(old_p)) if old_p[i] != new.p[i]]
    print(f"\nuserdata: {ud['first']}-{linux_start - 1} ({(linux_start - ud['first']) * S / 2**30:.2f} GiB, "
          f"was {(ud['last'] - ud['first'] + 1) * S / 2**30:.2f} GiB)")
    print(f"linux:    {linux_start}-{linux_last} ({(linux_last - linux_start + 1) * S / 2**30:.2f} GiB), "
          f"entry {linux_slot + 1}, type {LINUX_FS}, GUID {linux_guid}")
    if a.esp_mib > 0:
        print(f"esp:      {esp_start}-{esp_last} ({(esp_last - esp_start + 1) * S / 2**20:.2f} MiB), "
              f"entry {esp_slot + 1}, type {ESP_TYPE}, GUID {esp_guid}")
        print(f"layout:   {lp}")
    print(f"primary bytes changed: {len(changed)}, all in LBA "
          f"{sorted({c // S for c in changed})} (header + entries)")
    sha = lambda b: hashlib.sha256(b).hexdigest()
    print(f"sha256 {sha(new.p)}  {pp}\nsha256 {sha(new.b)}  {bp}")
    bseek = g.alt - (BACKUP_LBAS - 1)
    print(f"""
# PRINTED ONLY — REVIEW CAREFULLY BEFORE RUNNING.
# WARNING: Shrinking `userdata` invalidates its existing Android filesystem.
#          Back up Android data first; run `fastboot -w` (or factory reset)
#          after writing the new GPT so Android formats the resized userdata.
#
# 1. Confirm target disk is sda with 4096-byte sectors and {(g.alt + 1) * S // 512} 512-byte sectors:
#    lsblk -no PKNAME /dev/disk/by-partlabel/userdata
#    blockdev --getss --getsz /dev/sda
# 2. Write the primary and backup GPT (requires sda writable and userdata unmounted):
#    dd of=/dev/sda bs={S} seek=0 count={PRIMARY_LBAS} conv=fsync oflag=direct status=none < '{pp}'
#    dd of=/dev/sda bs={S} seek={bseek} count={BACKUP_LBAS} conv=fsync oflag=direct status=none < '{bp}'
#    blockdev --rereadpt /dev/sda || partx -u /dev/sda
# 3. Read back and verify both SHA-256 hashes match the values printed above:
#    dd if=/dev/sda bs={S} count={PRIMARY_LBAS} status=none | sha256sum
#    dd if=/dev/sda bs={S} skip={bseek} count={BACKUP_LBAS} status=none | sha256sum
# 4. Rollback (restore original GPT from your saved dumps):
#    dd of=/dev/sda bs={S} seek=0 count={PRIMARY_LBAS} conv=fsync oflag=direct status=none < '{a.primary}'
#    dd of=/dev/sda bs={S} seek={bseek} count={BACKUP_LBAS} conv=fsync oflag=direct status=none < '{a.backup}'""")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check", help="validate primary + backup GPT dumps of sda")
    c.add_argument("primary")
    c.add_argument("backup")
    m = sub.add_parser("make", help="shrink userdata and append linux (+ esp) partitions")
    m.add_argument("primary")
    m.add_argument("backup")
    m.add_argument("--gib", type=int, required=True, help="size of `linux` root partition in GiB (e.g. 64)")
    m.add_argument("--esp-mib", type=int, default=512,
                   help=f"size of FAT32 `esp` partition in MiB (default: 512; >= {MIN_ESP_MIB}, or 0 to omit)")
    m.add_argument("--guid", help="partition GUID for `linux` (default: random)")
    m.add_argument("--esp-guid", help="partition GUID for `esp` (default: random)")
    m.add_argument("-o", "--output", required=True, help="output directory for new GPT images and esp-layout.json")
    a = ap.parse_args()
    {"check": cmd_check, "make": cmd_make}[a.cmd](a)


if __name__ == "__main__":
    main()
