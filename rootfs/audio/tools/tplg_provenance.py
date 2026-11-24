#!/usr/bin/env python3
"""Check whether AudioReach module-config payloads in topology .bin files occur
in an OEM ACDB file.  Usage: tplg_provenance.py ACDB BIN [BIN...]

Each .bin is a run of ALSA topology vendor arrays (size, type, num_elems, ...).
Arrays of type 0x01001006 (SND_SOC_AR_TPLG_MODULE_CFG_TYPE) hold a 16-byte
header and then APM param entries: miid, param_id, param_size, error, data.
For each entry, look for the param data (and param_id+size+data) in the ACDB.
"""
import hashlib
import struct
import sys

CFG = 0x01001006


def entries(blob):
    off = 0
    while off + 12 <= len(blob):
        size, typ, _n = struct.unpack_from("<III", blob, off)
        if size < 12 or off + size > len(blob):
            raise ValueError(f"bad array at {off:#x}: size {size}")
        if typ == CFG:
            p, end = off + 16, off + size
            while p + 16 <= end:
                miid, pid, psz, err = struct.unpack_from("<IIII", blob, p)
                data = blob[p + 16:p + 16 + psz]
                yield miid, pid, psz, err, data
                p += 16 + ((psz + 7) & ~7)
            if p != end:
                # try 4-byte alignment instead
                yield ("misaligned", off, p, end)
        off += size
    if off != len(blob):
        raise ValueError(f"trailing {len(blob) - off} bytes")


def main():
    acdb = open(sys.argv[1], "rb").read()
    print("acdb sha256", hashlib.sha256(acdb).hexdigest(), len(acdb), "bytes")
    tot_b = tot_found = 0
    for path in sys.argv[2:]:
        blob = open(path, "rb").read()
        name = path.rsplit("/", 1)[-1]
        rows = []
        for e in entries(blob):
            if e[0] == "misaligned":
                rows.append(f"    MISALIGNED array at {e[1]:#x}: parsed to {e[2]:#x}, end {e[3]:#x}")
                continue
            miid, pid, psz, err, data = e
            hdr = struct.pack("<II", pid, psz) + data
            if psz == 0:
                where = "empty"
            elif hdr in acdb:
                where = f"pid+size+data at acdb {acdb.find(hdr):#x}"
            elif data in acdb:
                where = f"data at acdb {acdb.find(data):#x} (x{acdb.count(data)})"
            elif not any(data):
                where = "all zero, not in acdb"
            else:
                where = "NOT FOUND"
            if psz >= 16:
                tot_b += psz
                if where.startswith(("pid", "data")):
                    tot_found += psz
            rows.append(f"    miid {miid:#06x} pid {pid:#010x} size {psz:6d}: {where}")
        print(f"{name}: {len(blob)} bytes")
        print("\n".join(rows))
    print(f"payload bytes in entries >= 16 B: {tot_found}/{tot_b} found in the ACDB")


if __name__ == "__main__":
    main()
