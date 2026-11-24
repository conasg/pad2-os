"""Extract the OnePlus Pad 2 OPPO SPLASH LOGO! directory (requires Pillow)."""
import argparse
import io
import os
from pathlib import Path
import re
import struct
import zlib

from PIL import Image

TABLE = 0x4120
DATA = 0x8000
ENTRY = struct.Struct("<III116s")
MIB = 1024 * 1024


def directory(blob):
    if len(blob) < DATA or blob[0x4000:0x400c] != b"SPLASH LOGO!":
        raise ValueError("missing OPPO SPLASH LOGO! header at 0x4000")
    count, = struct.unpack_from("<I", blob, 0x410c)
    if not 1 <= count <= (DATA - TABLE) // ENTRY.size:
        raise ValueError(f"invalid directory count {count}")
    entries = []
    spans = []
    total = 0
    for i in range(count):
        rel, raw, stored, field = ENTRY.unpack_from(blob, TABLE + i * ENTRY.size)
        name, terminator, _ = field.partition(b"\0")
        if not terminator or not re.fullmatch(rb"[A-Za-z0-9_-]*", name):
            raise ValueError(f"entry {i}: invalid image name")
        start = DATA + rel
        total += raw
        if not 54 <= raw <= 64 * MIB or total > 512 * MIB:
            raise ValueError(f"entry {i}: invalid expanded size or total")
        if stored == 0 or start + stored > len(blob):
            raise ValueError(f"entry {i}: payload outside input")
        spans.append((start, start + stored))
        entries.append((name.decode(), start, stored, raw))
    spans.sort()
    if any(a[1] > b[0] for a, b in zip(spans, spans[1:])):
        raise ValueError("overlapping payloads")
    return entries


def decode(blob, start, stored, raw):
    stream = zlib.decompressobj(31)
    bmp = stream.decompress(memoryview(blob)[start:start + stored], raw + 1)
    if len(bmp) != raw or not stream.eof or stream.unused_data:
        raise ValueError("gzip boundary or expanded size mismatch")
    size, = struct.unpack_from("<I", bmp, 2)
    pixels, dib, w, h, planes, bits, compression, bitmap_size = struct.unpack_from(
        "<IIiiHHII", bmp, 10)
    if bmp[:2] != b"BM" or size != raw or dib != 40 or planes != 1:
        raise ValueError("invalid BMP header")
    if compression or bits not in (8, 24):
        raise ValueError("expected indexed8 or BGR24 BI_RGB")
    if not (0 < w <= 8192 and 0 < h <= 8192 and w * h <= 16 * MIB):
        raise ValueError("invalid BMP dimensions")
    colors, = struct.unpack_from("<I", bmp, 46)
    palette = (colors or 256) if bits == 8 else 0
    stride = ((w * bits + 31) // 32) * 4
    if (palette > 256 or pixels < 54 + palette * 4 or
            pixels + stride * h > raw or
            (bitmap_size and not stride * h <= bitmap_size <= raw - pixels)):
        raise ValueError("invalid BMP palette or raster extent")
    with Image.open(io.BytesIO(bmp), formats=["BMP"]) as image:
        return image.convert("RGB"), bits


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path, nargs="?", help="new PNGs (omit to list only)")
    args = parser.parse_args()
    try:
        with args.input.open("rb") as source:
            if os.fstat(source.fileno()).st_size > 64 * MIB:
                raise ValueError("input exceeds 64 MiB")
            blob = source.read(64 * MIB + 1)
        if len(blob) > 64 * MIB:
            raise ValueError("input exceeds 64 MiB")
        entries = directory(blob)
        if args.output:
            args.output.mkdir(parents=True, exist_ok=True)
        print("idx name width height encoding offset stored_bytes bmp_bytes")
        for i, (name, start, stored, raw) in enumerate(entries):
            try:
                image, bits = decode(blob, start, stored, raw)
            except (ValueError, OSError, zlib.error) as exc:
                raise ValueError(f"entry {i} ({name}): {exc}") from exc
            encoding = "BGR24" if bits == 24 else "indexed8"
            print(i, name or "-", *image.size, f"gzip/BMP/{encoding}", hex(start), stored, raw)
            if args.output:
                path = args.output / f"{i:02}-{name or 'unnamed'}.png"
                with path.open("xb") as out:
                    image.save(out, "PNG")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{parser.prog}: {exc}\n")


if __name__ == "__main__":
    main()
