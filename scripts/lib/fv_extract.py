#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Extract DXE drivers from a Qualcomm `uefi`/`xbl` partition image (read-only).

    fv_extract.py uefi_a.img OUTDIR

Finds every firmware volume (_FVH) in the image, walks FFS files (descending
into LZMA-compressed and nested volumes) and writes, per file with a UI name:
    OUTDIR/<UiName>.efi     PE32 section
    OUTDIR/<UiName>.depex   DXE_DEPEX section (if any)
    OUTDIR/raw/<guid>.bin   RAW sections (config files etc.)
plus OUTDIR/index.tsv (guid, type, ui name, sha256 of the PE).
"""
import hashlib
import lzma
import os
import struct
import sys
import uuid
import zlib

LZMA_GUID = uuid.UUID("EE4E5898-3914-4259-9D6E-DC7BD79403CF")
GZIP_GUID = uuid.UUID("1D301FE9-BE79-4353-91C2-D23BC959AE0C")   # Qualcomm gzip section
FFS_TYPES = {1: "RAW", 2: "FREEFORM", 3: "SEC", 4: "PEI_CORE", 5: "DXE_CORE", 6: "PEIM", 7: "DRIVER",
             8: "COMBINED", 9: "APPLICATION", 0xA: "MM", 0xB: "FV_IMAGE", 0xF0: "PAD"}


def guid(b):
    return str(uuid.UUID(bytes_le=bytes(b[:16]))).upper()


def u24(b, o):
    return b[o] | b[o + 1] << 8 | b[o + 2] << 16


class Extractor:
    def __init__(self, out):
        self.out = out
        self.index = []
        os.makedirs(os.path.join(out, "raw"), exist_ok=True)

    def sections(self, data, ctx):
        o = 0
        while o + 4 <= len(data):
            size, typ = u24(data, o), data[o + 3]
            hdr = 4
            if size == 0xFFFFFF:
                size, hdr = struct.unpack_from("<I", data, o + 4)[0], 8
            if size < hdr or o + size > len(data):
                break
            body = data[o + hdr:o + size]
            if typ == 0x02:                                   # GUID defined
                g = uuid.UUID(bytes_le=bytes(body[:16]))
                doff = struct.unpack_from("<H", body, 16)[0] - hdr
                if g == LZMA_GUID:
                    self.sections(lzma.LZMADecompressor(lzma.FORMAT_ALONE).decompress(bytes(body[doff:])), ctx)
                elif g == GZIP_GUID:
                    self.sections(zlib.decompress(bytes(body[doff:]), 16 + zlib.MAX_WBITS), ctx)
                else:
                    self.sections(body[doff:], ctx)
            elif typ == 0x17:                                 # FV image
                self.volume(body, 0)
            elif typ == 0x10:
                ctx["pe"] = bytes(body)
            elif typ == 0x13:
                ctx["depex"] = bytes(body)
            elif typ == 0x15:
                ctx["ui"] = bytes(body).decode("utf-16-le").rstrip("\0")
            elif typ == 0x19:
                ctx.setdefault("raw", []).append(bytes(body))
            o = (o + size + 3) & ~3

    def volume(self, data, base):
        if data[base + 40:base + 44] != b"_FVH":
            return 0
        fvlen = struct.unpack_from("<Q", data, base + 32)[0]
        hlen = struct.unpack_from("<H", data, base + 48)[0]
        ext = struct.unpack_from("<H", data, base + 52)[0]
        o = hlen
        if ext:
            o = ext + struct.unpack_from("<I", data, base + ext + 16)[0]
        o = (o + 7) & ~7
        fv = data[base:base + fvlen]
        while o + 24 <= len(fv):
            if fv[o:o + 24] == b"\xff" * 24:
                break
            name, typ, attr = guid(fv[o:o + 16]), fv[o + 18], fv[o + 19]
            size, hdr = u24(fv, o + 20), 24
            if attr & 0x01:
                size, hdr = struct.unpack_from("<Q", fv, o + 24)[0], 32
            if size < hdr or o + size > len(fv):
                break
            ctx = {}
            if typ not in (0xF0,):
                self.sections(fv[o + hdr:o + size], ctx)
            self.emit(name, typ, ctx)
            o = (o + size + 7) & ~7
        return fvlen

    def emit(self, name, typ, ctx):
        ui = ctx.get("ui", "")
        pe = ctx.get("pe")
        if pe and ui:
            open(os.path.join(self.out, ui + ".efi"), "wb").write(pe)
            if "depex" in ctx:
                open(os.path.join(self.out, ui + ".depex"), "wb").write(ctx["depex"])
        for i, raw in enumerate(ctx.get("raw", [])):
            fn = ui if ui and not pe and len(ctx["raw"]) == 1 else f"{name}-{i}.bin"
            open(os.path.join(self.out, "raw", fn), "wb").write(raw)
        self.index.append((name, FFS_TYPES.get(typ, hex(typ)), ui,
                           hashlib.sha256(pe).hexdigest() if pe else "", len(pe or b"")))


def main():
    src, out = sys.argv[1], sys.argv[2]
    data = open(src, "rb").read()
    ex = Extractor(out)
    i, count = 0, 0
    while True:
        i = data.find(b"_FVH", i)
        if i < 0:
            break
        if i >= 40 and ex.volume(data, i - 40):
            count += 1
        i += 4
    with open(os.path.join(out, "index.tsv"), "w") as f:
        for row in ex.index:
            f.write("\t".join(str(x) for x in row) + "\n")
    pes = sum(1 for r in ex.index if r[3])
    print(f"{src}: {count} top-level volume(s), {len(ex.index)} files, {pes} PE images -> {out}")


if __name__ == "__main__":
    main()
