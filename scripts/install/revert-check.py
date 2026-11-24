#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Read-only checks for the return to stock OxygenOS (docs/REVERT.md).

Nothing here talks to the tablet. Commands that would write are only printed.

  revert-check.py manifest  ZIP                      partitions in the payload: size, SHA-256,
                                                     operation types, never-write flags
  revert-check.py compare   ZIP BACKUP [--slot a|b]  payload hashes vs the backup's partition
                                                     images (first new_size bytes of each)
  revert-check.py verify    ZIP DIR                  extracted DIR/<name>.img vs payload hashes
  revert-check.py extract   ZIP DIR [NAMES]          extract (all, or comma-separated NAMES),
                                                     each checked against its payload hash
  revert-check.py commands  ZIP DIR [--slot b]       print (never run) the flash commands for the
                                                     non-firmware images in DIR (docs/REVERT.md R4, R5)
  revert-check.py device-script ZIP [--slot a|b]     print a read-only shell script for the tablet
                                                     (Debian or Android root) that hashes each A/B
                                                     partition's first new_size bytes
  revert-check.py live-compare ZIP FILE [--backup B] compare that script's output with the payload
                                                     (and with the backup's partitions)
  revert-check.py lpdump    SUPER_HEAD               logical partitions in the first 1 MiB of super
  revert-check.py bootimg   IMG...                   boot/init_boot header: version, sizes, OS
                                                     version and patch level, SHA-256
  revert-check.py mbn-verify IMG...                  signed Qualcomm images (xbl, abl, tz, ...):
                                                     segment hashes vs the signed hash table,
                                                     anti-rollback value, certificate chain and
                                                     root, OEM signature (needs openssl)

ZIP is the full OTA (payload.bin stored uncompressed), BACKUP the device-backup folder
(its partitions/ subfolder holds <name>_<slot>.img). Run with python3 -I.
"""
import argparse
import bz2
import hashlib
import lzma
import os
import struct
import subprocess
import tempfile
import sys
import zipfile

# docs/SAFETY.md rule 3, plus partitions that must never come from another source.
NEVER_WRITE = {
    "xbl", "xbl_config", "xbl_ramdump", "abl", "uefi", "uefisecapp", "hyp", "tz", "aop",
    "aop_config", "devcfg", "uefivarstore", "devinfo", "persist", "nonmodemst1",
    "nonmodemst2", "ocdt", "secdata", "spunvm", "vm-persist", "frp", "ddr", "cdt",
    "oplusreserve1", "oplusreserve2", "oplusreserve3", "oplusreserve4", "oplusreserve5",
}
# Firmware/boot-chain images in an A/B OTA that rule 3's "any other firmware" covers.
FIRMWARE = NEVER_WRITE | {
    "cpucp", "cpucp_dtb", "qupfw", "shrm", "keymaster", "featenabler", "imagefv",
    "engineering_cdt", "oplus_sec", "bluetooth", "dsp", "modem", "splash",
}
OPS = {0: "REPLACE", 1: "REPLACE_BZ", 2: "MOVE", 3: "BSDIFF", 4: "SOURCE_COPY",
       5: "SOURCE_BSDIFF", 6: "ZERO", 7: "DISCARD", 8: "REPLACE_XZ", 9: "PUFFDIFF",
       10: "BROTLI_BSDIFF", 11: "ZUCCHINI", 12: "LZ4DIFF_BSDIFF", 13: "LZ4DIFF_PUFFDIFF",
       14: "REPLACE_ZSTD"}


def varint(b, i):
    r = s = 0
    while True:
        c = b[i]
        i += 1
        r |= (c & 0x7F) << s
        s += 7
        if c < 0x80:
            return r, i


def fields(b):
    """Minimal protobuf decoder: list of (field number, value)."""
    i, out = 0, []
    while i < len(b):
        k, i = varint(b, i)
        f, t = k >> 3, k & 7
        if t == 0:
            v, i = varint(b, i)
        elif t == 2:
            n, i = varint(b, i)
            v = b[i:i + n]
            i += n
        elif t == 1:
            v = b[i:i + 8]
            i += 8
        elif t == 5:
            v = b[i:i + 4]
            i += 4
        else:
            raise ValueError(f"wire type {t}")
        out.append((f, v))
    return out


def first(fl, n, default=None):
    for f, v in fl:
        if f == n:
            return v
    return default


class Payload:
    def __init__(self, zpath):
        zf = zipfile.ZipFile(zpath)
        info = zf.getinfo("payload.bin")
        if info.compress_type != 0:
            sys.exit("payload.bin is compressed in the zip; not a full OTA")
        self.fh = open(zpath, "rb")
        self.fh.seek(info.header_offset)
        lh = self.fh.read(30)
        n, e = struct.unpack("<HH", lh[26:30])
        base = info.header_offset + 30 + n + e
        self.fh.seek(base)
        hdr = self.fh.read(24)
        if hdr[:4] != b"CrAU":
            sys.exit("payload.bin: bad magic")
        self.version, msz, ssz = struct.unpack(">QQI", hdr[4:24])
        man = fields(self.fh.read(msz))
        self.data0 = base + 24 + msz + ssz
        self.block = first(man, 3, 4096)
        self.timestamp = first(man, 14)
        self.parts = []
        for f, v in man:
            if f != 13:
                continue
            pf = fields(v)
            new = fields(first(pf, 7, b""))
            old = first(pf, 6)
            ops = [fields(x) for g, x in pf if g == 8]
            self.parts.append({
                "name": first(pf, 1).decode(),
                "size": first(new, 1),
                "sha256": first(new, 2, b"").hex(),
                "delta": old is not None and len(old) > 0,
                "ops": ops,
                "version": (first(pf, 17) or b"").decode(errors="replace"),
            })
        self.groups = []
        dpm = first(man, 15)
        if dpm:
            for f, v in fields(dpm):
                if f == 1:
                    g = fields(v)
                    self.groups.append((first(g, 1).decode(), first(g, 2, 0),
                                        [x.decode() for k, x in g if k == 3]))

    def dynamic(self):
        return {p for _, _, names in self.groups for p in names}

    def extract(self, part, outpath):
        bs = self.block
        with open(outpath, "wb") as out:
            out.truncate(part["size"])
            for op in part["ops"]:
                t = first(op, 1, 0)
                exts = [dict(fields(y)) for h, y in op if h == 6]
                self.fh.seek(self.data0 + first(op, 2, 0))
                d = self.fh.read(first(op, 3, 0))
                if t == 8:
                    d = lzma.decompress(d)
                elif t == 1:
                    d = bz2.decompress(d)
                elif t == 6:
                    d = b"\0" * sum(x.get(2, 0) for x in exts) * bs
                elif t != 0:
                    sys.exit(f"{part['name']}: operation {OPS.get(t, t)} not supported "
                             "(a delta payload? use the full REVERT package)")
                p = 0
                for x in exts:
                    out.seek(x.get(1, 0) * bs)
                    n = x.get(2, 0) * bs
                    out.write(d[p:p + n])
                    p += n


def sha256_prefix(path, size):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        left = size
        while left:
            b = f.read(min(left, 1 << 22))
            if not b:
                return None  # shorter than the payload image
            h.update(b)
            left -= len(b)
    return h.hexdigest()


def flag(name):
    if name in NEVER_WRITE:
        return "NEVER-WRITE"
    if name in FIRMWARE:
        return "firmware"
    return ""


def cmd_manifest(a):
    p = Payload(a.zip)
    dyn = p.dynamic()
    print(f"payload v{p.version}, block {p.block}, max_timestamp {p.timestamp}, "
          f"{len(p.parts)} partitions")
    for name, size, names in p.groups:
        print(f"dynamic group {name}: {size} bytes max: {' '.join(names)}")
    print(f"{'partition':<18}{'bytes':>13}  {'kind':<8}{'flag':<12}{'ops':<36}sha256")
    tot = 0
    for q in p.parts:
        ops = sorted({OPS.get(first(o, 1, 0), "?") for o in q["ops"]})
        kind = "dynamic" if q["name"] in dyn else "A/B"
        tot += q["size"]
        print(f"{q['name']:<18}{q['size']:>13}  {kind:<8}{flag(q['name']):<12}"
              f"{','.join(ops):<36}{q['sha256']}")
        if q["delta"]:
            print("   ^ has old_partition_info: this is a DELTA payload, not a full one")
    print(f"total {tot} bytes")


def cmd_compare(a):
    p = Payload(a.zip)
    dyn = p.dynamic()
    slots = [a.slot] if a.slot else ["a", "b"]
    print(f"{'partition':<18}{'flag':<12}" + "".join(f"{'slot ' + s:<12}" for s in slots))
    for q in p.parts:
        row = f"{q['name']:<18}{flag(q['name']):<12}"
        for s in slots:
            if q["name"] in dyn:
                st = "in super"
            else:
                f = os.path.join(a.backup, "partitions", f"{q['name']}_{s}.img")
                if not os.path.exists(f):
                    st = "no backup"
                else:
                    h = sha256_prefix(f, q["size"])
                    st = "SAME" if h == q["sha256"] else ("short" if h is None else "differs")
            row += f"{st:<12}"
        print(row)
    print("SAME = the backup's partition starts with exactly the payload's image "
          "(the rest of the partition is not covered by the payload hash).")


def cmd_verify(a):
    p = Payload(a.zip)
    bad = 0
    for q in p.parts:
        f = os.path.join(a.dir, q["name"] + ".img")
        if not os.path.exists(f):
            continue
        ok = os.path.getsize(f) == q["size"] and sha256_prefix(f, q["size"]) == q["sha256"]
        bad += not ok
        print(f"{q['name']:<18}{'OK' if ok else 'MISMATCH'}")
    sys.exit(1 if bad else 0)


def cmd_extract(a):
    p = Payload(a.zip)
    want = set(a.names.split(",")) if a.names else None
    os.makedirs(a.dir, exist_ok=True)
    bad = 0
    for q in p.parts:
        if want is not None and q["name"] not in want:
            continue
        f = os.path.join(a.dir, q["name"] + ".img")
        p.extract(q, f)
        ok = sha256_prefix(f, q["size"]) == q["sha256"]
        bad += not ok
        print(f"{q['name']:<18}{q['size']:>13}  {'OK' if ok else 'HASH MISMATCH'}")
    sys.exit(1 if bad else 0)


def cmd_commands(a):
    p = Payload(a.zip)
    dyn = p.dynamic()
    phys = [q["name"] for q in p.parts if q["name"] not in dyn and q["name"] not in FIRMWARE]
    phys.sort(key=lambda n: n.startswith("vbmeta"))
    fw = [q["name"] for q in p.parts if q["name"] in FIRMWARE]
    s = a.slot
    print("# PRINTED ONLY. Follow docs/REVERT.md; every write needs the owner's OK.")
    print(f"# Bootloader fastboot, slot {s} must be the target (fastboot getvar current-slot).")
    for n in phys:
        print(f"fastboot flash {n}_{s} '{os.path.join(a.dir, n + '.img')}'")
    print(f"# NOT flashed (firmware: slot {s} keeps what it has; docs/REVERT.md):")
    print("#   " + " ".join(fw))
    print("# Userspace fastboot (fastbootd) on the same slot:")
    print("fastboot reboot fastboot")
    print("fastboot getvar is-userspace     # must say yes")
    print(f"fastboot getvar current-slot     # must say {s}")
    for q in p.parts:
        if q["name"] in dyn:
            print(f"fastboot flash {q['name']} '{os.path.join(a.dir, q['name'] + '.img')}'")


def cmd_device_script(a):
    p = Payload(a.zip)
    dyn = p.dynamic()
    slots = [a.slot] if a.slot else ["a", "b"]
    print("# Read-only: hashes the first N bytes of each partition. Run as root on the tablet.")
    print("D=/dev/disk/by-partlabel; [ -e $D/boot_a ] || D=/dev/block/by-name")
    for s in slots:
        for q in p.parts:
            if q["name"] in dyn:
                continue
            n = f"{q['name']}_{s}"
            print(f"echo \"{n} $(head -c {q['size']} $D/{n} | sha256sum | cut -d' ' -f1)\"")


def cmd_live_compare(a):
    p = Payload(a.zip)
    want = {q["name"]: q["sha256"] for q in p.parts}
    seen = 0
    for line in open(a.file):
        w = line.split()
        if len(w) != 2 or "_" not in w[0]:
            continue
        base, s = w[0].rsplit("_", 1)
        if base not in want:
            continue
        seen += 1
        st = "SAME" if w[1] == want[base] else "differs"
        line = f"{w[0]:<20}{flag(base):<12}payload {st:<9}"
        if a.backup:
            f = os.path.join(a.backup, "partitions", w[0] + ".img")
            size = next(q["size"] for q in p.parts if q["name"] == base)
            bh = sha256_prefix(f, size) if os.path.exists(f) else None
            line += "backup " + ("SAME" if bh == w[1] else "differs" if bh else "-")
        print(line)
    if not seen:
        sys.exit("no hash lines found")


def cmd_lpdump(a):
    d = open(a.file, "rb").read()
    g = 4096
    magic, ssize = struct.unpack_from("<II", d, g)
    if magic != 0x616C4467:
        sys.exit("no LP geometry at 4096: not the start of super")
    mmax, nslots, lbs = struct.unpack_from("<III", d, g + 40)
    print(f"geometry: metadata_max_size {mmax}, slots {nslots}, logical block {lbs}")
    for slot in range(nslots):
        h = 4096 + 2 * 4096 + slot * mmax
        if h + 128 > len(d):
            print(f"slot {slot}: beyond the dump")
            continue
        magic, major, minor, hsize = struct.unpack_from("<IHHI", d, h)
        if magic != 0x414C5030:
            print(f"slot {slot}: no metadata header")
            continue
        tsize = struct.unpack_from("<I", d, h + 44)[0]
        desc = [struct.unpack_from("<III", d, h + 80 + 12 * i) for i in range(4)]
        flags = struct.unpack_from("<I", d, h + 128)[0] if hsize >= 132 else 0
        t = h + hsize

        def table(i):
            off, num, esz = desc[i]
            return [d[t + off + k * esz:t + off + (k + 1) * esz] for k in range(num)]
        exts = [struct.unpack("<QIQI", e) for e in table(1)]
        groups = [(e[:36].rstrip(b"\0").decode(), struct.unpack_from("<IQ", e, 36)) for e in table(2)]
        devs = [(e[24:60].rstrip(b"\0").decode(), struct.unpack_from("<QIIQ", e, 0)) for e in table(3)]
        print(f"slot {slot} ({'_' + 'ab'[slot] if slot < 2 else slot}): metadata v{major}.{minor}, "
              f"header flags {flags:#x}{' (VIRTUAL_AB_DEVICE)' if flags & 1 else ''}")
        for name, (first_lba, align_, aoff, size) in devs:
            print(f"  block device {name}: {size} bytes, first logical sector {first_lba}")
            devsize = size
        for name, (gfl, gmax) in groups:
            print(f"  group {name}: max {gmax}")
        used = 0
        for e in table(0):
            name = e[:36].rstrip(b"\0").decode()
            attr, fe, ne, gi = struct.unpack_from("<IIII", e, 36)
            sectors = sum(exts[k][0] for k in range(fe, fe + ne))
            used += sectors * 512
            print(f"  {name:<24}{sectors * 512:>13} bytes  group {groups[gi][0]:<28}"
                  f"{'readonly ' if attr & 1 else ''}{'updated' if attr & 4 else ''}")
        print(f"  allocated {used} of {devsize} bytes (free {devsize - used}, before alignment)")


def cmd_bootimg(a):
    for path in a.images:
        d = open(path, "rb").read()
        h = hashlib.sha256(d).hexdigest()
        if d[:8] != b"ANDROID!":
            print(f"{path}: not an Android boot image ({len(d)} bytes, sha256 {h})")
            continue
        ks, rs, osv, hs = struct.unpack_from("<IIII", d, 8)
        hv = struct.unpack_from("<I", d, 40)[0]
        o, pl = osv >> 11, osv & 0x7FF
        print(f"{path}: header v{hv}, kernel {ks}, ramdisk {rs}, os {(o >> 14) & 0x7F}."
              f"{(o >> 7) & 0x7F}.{o & 0x7F}, patch {2000 + (pl >> 4)}-{pl & 0xF:02d}, "
              f"{len(d)} bytes, sha256 {h}")


def _der_len(b, i):
    n = b[i + 1]
    if n < 0x80:
        return 2 + n
    k = n & 0x7F
    return 2 + k + int.from_bytes(b[i + 2:i + 2 + k], "big")


def _elf_phdrs(d):
    if d[:4] != b"\x7fELF":
        return None
    if d[4] == 2:
        phoff = struct.unpack_from("<Q", d, 0x20)[0]
        es, n = struct.unpack_from("<HH", d, 0x36)
        return [struct.unpack_from("<IIQQQQ", d, phoff + i * es)[:2] +
                struct.unpack_from("<IIQQQQ", d, phoff + i * es)[2:3] +
                struct.unpack_from("<IIQQQQ", d, phoff + i * es)[5:6] for i in range(n)]
    phoff = struct.unpack_from("<I", d, 0x1C)[0]
    es, n = struct.unpack_from("<HH", d, 0x2A)
    out = []
    for i in range(n):
        t, off, va, pa, fsz, msz, fl = struct.unpack_from("<IIIIIII", d, phoff + i * es)
        out.append((t, fl, off, fsz))
    return out


def _mbn_one(d, label):
    ph = _elf_phdrs(d)
    hs = [i for i, x in enumerate(ph) if (x[1] >> 24) & 7 == 2] if ph else []
    if not hs:
        return False
    hi = hs[0]
    off = ph[hi][2]
    _, ver, cm, qm, om, ht, qs, qc, osz, oc = struct.unpack_from("<10I", d, off)
    common = struct.unpack_from("<6I", d, off + 40)
    alg = common[4]
    hl, hf = (48, hashlib.sha384) if alg == 3 else (32, hashlib.sha256)
    tab = d[off + 40 + cm + qm + om:off + 40 + cm + qm + om + ht]
    bad = []
    for i, (t, fl, o, fsz) in enumerate(ph):
        e = tab[i * hl:(i + 1) * hl]
        if i == hi or fsz == 0 or not any(e):
            continue
        if hf(d[o:o + fsz]).digest() != e:
            bad.append(i)
    oem_md = struct.unpack_from("<4I", d, off + 40 + cm + qm) if om else None
    arb = oem_md[2] if oem_md else None
    p = off + 40 + cm + qm + om + ht + qs + qc
    sig = d[p:p + osz]
    sig = sig[:_der_len(sig, 0)]
    blob, certs, i = d[p + osz:p + osz + oc], [], 0
    while i < len(blob) and blob[i] == 0x30:
        n = _der_len(blob, i)
        certs.append(blob[i:i + n])
        i += n
    sig_st = chain_st = "?"
    with tempfile.TemporaryDirectory() as t:
        def run(*a):
            return subprocess.run(a, capture_output=True, text=True)
        pems = []
        for k, c in enumerate(certs):
            open(f"{t}/c{k}.der", "wb").write(c)
            run("openssl", "x509", "-inform", "DER", "-in", f"{t}/c{k}.der", "-out", f"{t}/c{k}.pem")
            pems.append(f"{t}/c{k}.pem")
        if certs:
            run("openssl", "x509", "-in", pems[0], "-pubkey", "-noout", "-out", f"{t}/pub.pem")
            open(f"{t}/sig", "wb").write(sig)
            open(f"{t}/data", "wb").write(d[off:off + 40 + cm + qm + om + ht])
            r = run("openssl", "dgst", "-sha384", "-verify", f"{t}/pub.pem", "-signature", f"{t}/sig", f"{t}/data")
            # double-signed (QTI + OEM) images sign a layout this tool doesn't reproduce
            sig_st = "OK" if "OK" in r.stdout else ("n/a (double-signed)" if qs else "FAIL")
            open(f"{t}/inter.pem", "w").write("".join(open(x).read() for x in pems[1:-1]))
            v = run("openssl", "verify", "-no-CAfile", "-no-CApath", "-CAfile", pems[-1],
                    "-untrusted", f"{t}/inter.pem", "-ignore_critical", pems[0])
            chain_st = "OK" if v.returncode == 0 else "FAIL"
    root = hashlib.sha256(certs[-1]).hexdigest()[:16] if certs else "-"
    print(f"{label:<28} segments {'OK' if not bad else 'BAD ' + str(bad):<6} arb {arb}  "
          f"sig {sig_st:<20} chain {chain_st:<5} root {root}")
    return True


def cmd_mbn_verify(a):
    for path in a.images:
        d = open(path, "rb").read()
        name = os.path.basename(path)
        if _mbn_one(d, name):
            continue
        # xbl: a container with nested ELF images
        starts = []
        i = d.find(b"\x7fELF", 1)
        while i > 0:
            starts.append(i)
            i = d.find(b"\x7fELF", i + 1)
        found = False
        for k, s0 in enumerate(starts):
            end = starts[k + 1] if k + 1 < len(starts) else len(d)
            try:
                found |= _mbn_one(d[s0:end], f"{name}@{s0:#x}")
            except (struct.error, IndexError):
                pass
        if not found:
            print(f"{name:<28} no signed image found")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    m = sub.add_parser("manifest")
    m.add_argument("zip")
    c = sub.add_parser("compare")
    c.add_argument("zip")
    c.add_argument("backup")
    c.add_argument("--slot", choices=["a", "b"])
    v = sub.add_parser("verify")
    v.add_argument("zip")
    v.add_argument("dir")
    e = sub.add_parser("extract")
    e.add_argument("zip")
    e.add_argument("dir")
    e.add_argument("names", nargs="?")
    k = sub.add_parser("commands")
    k.add_argument("zip")
    k.add_argument("dir")
    k.add_argument("--slot", choices=["a", "b"], default="b")
    ds = sub.add_parser("device-script")
    ds.add_argument("zip")
    ds.add_argument("--slot", choices=["a", "b"])
    lc = sub.add_parser("live-compare")
    lc.add_argument("zip")
    lc.add_argument("file")
    lc.add_argument("--backup")
    lp = sub.add_parser("lpdump")
    lp.add_argument("file")
    bi = sub.add_parser("bootimg")
    bi.add_argument("images", nargs="+")
    mv = sub.add_parser("mbn-verify")
    mv.add_argument("images", nargs="+")
    a = ap.parse_args()
    {"manifest": cmd_manifest, "compare": cmd_compare, "verify": cmd_verify,
     "extract": cmd_extract, "commands": cmd_commands,
     "device-script": cmd_device_script, "live-compare": cmd_live_compare, "lpdump": cmd_lpdump,
     "bootimg": cmd_bootimg, "mbn-verify": cmd_mbn_verify}[a.cmd](a)


if __name__ == "__main__":
    main()
