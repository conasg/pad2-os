#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Plan the `linux` partition on UFS LUN 0 (sda): shrink userdata, add `linux` after it.
docs/REVERT.md R1b. Nothing here talks to the tablet; the dd commands are only printed.

  gpt-linux.py check PRIMARY BACKUP
      validate a dump of sda's GPT (PRIMARY = LBA 0-5, BACKUP = the last 5 LBAs)
  gpt-linux.py make PRIMARY BACKUP --gib N -o DIR
      write DIR/sda-gpt-primary-new.img and DIR/sda-gpt-backup-new.img: identical to the
      input except userdata's last LBA, a new entry `linux` (Linux filesystem type) from
      a 1 MiB-aligned start to the old last usable LBA, and the four CRCs. Prints the
      commands to write them (and to restore the originals).

The layout this expects (checked, else it refuses): 4096-byte sectors, entries at LBA 2,
userdata the last partition and ending at the last usable LBA, a free entry slot, and no
partition already named `linux`.
"""
import argparse
import hashlib
import os
import struct
import sys
import uuid
import zlib

S = 4096
LINUX_FS = uuid.UUID("0fc63daf-8483-4772-8e79-3d69d8477de4")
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
        self.cur, self.alt, self.first, self.last = struct.unpack_from("<QQQQ", h, 24)
        self.ent_lba, self.n, self.esz = struct.unpack_from("<QII", h, 72)
        if self.cur != 1 or self.ent_lba != 2 or self.esz != 128 or self.n * self.esz > S:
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
            out.append({"index": i, "name": e[56:128].decode("utf-16le").rstrip("\0"),
                        "type": uuid.UUID(bytes_le=e[:16]), "guid": uuid.UUID(bytes_le=e[16:32]),
                        "first": first, "last": last, "attr": attr})
        return out

    def show(self):
        print(f"sda: {self.alt + 1} sectors of {S} bytes ({(self.alt + 1) * S / 2**30:.2f} GiB), "
              f"usable {self.first}-{self.last}, {self.n} entry slots")
        for q in self.parts():
            print(f"  {q['index'] + 1:2} {q['name']:<18}{q['first']:>10}{q['last']:>10}"
                  f"{(q['last'] - q['first'] + 1) * S / 2**30:10.3f} GiB  type {q['type']}")

    def validate_layout(self):
        ps = self.parts()
        names = [q["name"] for q in ps]
        if "linux" in names:
            die("a partition named `linux` already exists")
        ud = [q for q in ps if q["name"] == "userdata"]
        if len(ud) != 1:
            die("no single userdata partition")
        ud = ud[0]
        if max(q["last"] for q in ps) != ud["last"] or ud["last"] != self.last:
            die("userdata is not the last partition ending at the last usable LBA")
        if len(ps) >= self.n:
            die("no free entry slot")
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


def load(a):
    return Gpt(open(a.primary, "rb").read(), open(a.backup, "rb").read())


def cmd_check(a):
    g = load(a)
    g.show()
    if any(q["name"] == "linux" for q in g.parts()):
        print("OK: CRCs valid, primary and backup agree; `linux` partition present.")
        return
    ud = g.validate_layout()
    print(f"OK: CRCs valid, primary and backup agree, userdata ({ud['index'] + 1}) is last "
          f"and ends at the last usable LBA; {g.n - len(g.parts())} free entry slots.")


def cmd_make(a):
    g = load(a)
    ud = g.validate_layout()
    size = a.gib * 2**30 // S
    start = (g.last + 1 - size) // 256 * 256          # 1 MiB aligned, rounded down
    if start <= ud["first"] + (16 * 2**30) // S:
        die("userdata would be left with less than 16 GiB")
    ents = bytearray(g.entries(g.p))
    struct.pack_into("<Q", ents, ud["index"] * g.esz + 40, start - 1)
    slot = next(i for i in range(g.n) if not any(ents[i * g.esz:i * g.esz + 16]))
    guid = uuid.UUID(a.guid) if a.guid else uuid.uuid4()
    e = LINUX_FS.bytes_le + guid.bytes_le + struct.pack("<QQQ", start, g.last, 0)
    e += "linux".encode("utf-16le").ljust(72, b"\0")
    ents[slot * g.esz:(slot + 1) * g.esz] = e
    g.finish(bytes(ents))
    new = Gpt(bytes(g.p), bytes(g.b))                # re-parse: CRCs and mirror checks
    os.makedirs(a.output, exist_ok=True)
    pp = os.path.join(a.output, "sda-gpt-primary-new.img")
    bp = os.path.join(a.output, "sda-gpt-backup-new.img")
    open(pp, "wb").write(new.p)
    open(bp, "wb").write(new.b)
    new.show()
    old_p, old_b = open(a.primary, "rb").read(), open(a.backup, "rb").read()
    changed = [i for i in range(len(old_p)) if old_p[i] != new.p[i]]
    print(f"\nuserdata: {ud['first']}-{start - 1} ({(start - ud['first']) * S / 2**30:.2f} GiB, "
          f"was {(ud['last'] - ud['first'] + 1) * S / 2**30:.2f})")
    print(f"linux:    {start}-{g.last} ({(g.last - start + 1) * S / 2**30:.2f} GiB), entry {slot + 1}, "
          f"type {LINUX_FS}, partition GUID {guid}")
    print(f"primary bytes changed: {len(changed)}, all in LBA "
          f"{sorted({c // S for c in changed})} (header + entries)")
    sha = lambda b: hashlib.sha256(b).hexdigest()
    print(f"sha256 {sha(new.p)}  {pp}\nsha256 {sha(new.b)}  {bp}")
    bseek = g.alt - (BACKUP_LBAS - 1)
    print(f"""
# PRINTED ONLY (docs/REVERT.md R1b). Debian running, NBD root, sda unused by it.
# confirm the disk first: expect "sda", 4096, {(g.alt + 1) * S // 512}
ssh root@172.16.42.1 'lsblk -no PKNAME /dev/disk/by-partlabel/userdata; blockdev --getss --getsz /dev/sda'
# write (owner's OK):
ssh root@172.16.42.1 'dd of=/dev/sda bs={S} seek=0 count={PRIMARY_LBAS} conv=fsync oflag=direct status=none' < '{pp}'
ssh root@172.16.42.1 'dd of=/dev/sda bs={S} seek={bseek} count={BACKUP_LBAS} conv=fsync oflag=direct status=none' < '{bp}'
ssh root@172.16.42.1 'blockdev --rereadpt /dev/sda || partx -u /dev/sda'
# read back (must equal the sha256 above):
ssh root@172.16.42.1 'dd if=/dev/sda bs={S} count={PRIMARY_LBAS} status=none | sha256sum'
ssh root@172.16.42.1 'dd if=/dev/sda bs={S} skip={bseek} count={BACKUP_LBAS} status=none | sha256sum'
# restore the original table (same commands with the saved dumps):
ssh root@172.16.42.1 'dd of=/dev/sda bs={S} seek=0 count={PRIMARY_LBAS} conv=fsync oflag=direct status=none' < '{a.primary}'
ssh root@172.16.42.1 'dd of=/dev/sda bs={S} seek={bseek} count={BACKUP_LBAS} conv=fsync oflag=direct status=none' < '{a.backup}'""")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check")
    c.add_argument("primary")
    c.add_argument("backup")
    m = sub.add_parser("make")
    m.add_argument("primary")
    m.add_argument("backup")
    m.add_argument("--gib", type=int, required=True)
    m.add_argument("--guid", help="partition GUID for linux (default: random)")
    m.add_argument("-o", "--output", required=True)
    a = ap.parse_args()
    {"check": cmd_check, "make": cmd_make}[a.cmd](a)


if __name__ == "__main__":
    main()
