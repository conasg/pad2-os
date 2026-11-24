"""Encode an extracted stock boot PNG as lossless palette runs in a UEFI header."""
import argparse
from itertools import groupby
from pathlib import Path

from PIL import Image

WIDTH, HEIGHT = 3000, 2120


def put_uint(out, number):
    while number >= 128:
        out.append((number & 127) | 128)
        number >>= 7
    out.append(number)


def encode(path):
    if path.stat().st_size > 32 * 1024 * 1024:
        raise ValueError("PNG exceeds 32 MiB")
    with Image.open(path, formats=["PNG"]) as im:
        if im.size != (WIDTH, HEIGHT) or im.mode != "RGB" or im.n_frames != 1:
            raise ValueError("expected a single RGB 3000x2120 extracted PNG")
        colors = im.getcolors(8)
        if not colors:
            raise ValueError("expected at most eight exact colours")
        palette = sorted(color for _, color in colors)
        indexes = {bytes(color): i for i, color in enumerate(palette)}
        out = bytearray()
        rows = (im.crop((0, y, WIDTH, y + 1)).tobytes() for y in range(HEIGHT))
        for row, copies in groupby(rows):
            put_uint(out, sum(1 for _ in copies))
            pixels = (row[i:i + 3] for i in range(0, len(row), 3))
            for color, run in groupby(pixels):
                length = sum(1 for _ in run)
                put_uint(out, ((length - 1) << 3) | indexes[color])
            if len(out) > 1024 * 1024:
                raise ValueError("run stream exceeds 1 MiB")
    return palette, out


DECODER = """
STATIC UINTN
Pad2SplashRead(CONST UINT8 **Cursor)
{
  UINTN Value = 0;
  UINTN Shift = 0;
  UINT8 Byte;
  do {
    Byte = *(*Cursor)++;
    Value |= (UINTN)(Byte & 127) << Shift;
    Shift += 7;
  } while (Byte & 128);
  return Value;
}

/* Trusted generated stream. Fb has Width pixels per row and a black background. */
STATIC VOID Pad2SplashDrawRuns(UINT32 *Fb, UINTN Width, UINTN Height,
                               CONST UINT32 *Colors, CONST UINT8 *Cursor)
{
  if (!Fb || Width < 3000 || Height < 2120 || Height > (~(UINTN)0 / sizeof(*Fb)) / Width)
    return;
  UINT32 *Row = Fb + ((Height - 2120) / 2) * Width + (Width - 3000) / 2;
  for (UINTN Y = 0; Y < 2120; ) {
    UINTN Copies = Pad2SplashRead(&Cursor);
    for (UINTN X = 0; X < 3000; ) {
      UINTN Code = Pad2SplashRead(&Cursor);
      UINTN Length = (Code >> 3) + 1;
      UINT32 Color = Colors[Code & 7];
      for (UINTN J = 0; J < Copies; ++J)
        for (UINTN I = 0; I < Length; ++I)
          Row[J * Width + X + I] = Color;
      X += Length;
    }
    Y += Copies;
    if (Y < 2120)
      Row += Copies * Width;
  }
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("png", type=Path)
    parser.add_argument("header", type=Path)
    parser.add_argument("--without-android", type=Path,
                        help="include a second stock PNG for Linux")
    args = parser.parse_args()
    try:
        images = [("Pad2Splash", *encode(args.png))]
        if args.without_android:
            images.append(("Pad2SplashLinux", *encode(args.without_android)))
        with args.header.open("x", encoding="ascii", newline="\n") as header:
            header.write("#ifndef PAD2_SPLASH_H\n#define PAD2_SPLASH_H\n")
            header.write(DECODER)
            for name, palette, data in images:
                header.write(f"STATIC CONST UINT32 {name}Colors[] = {{\n  ")
                header.write(", ".join("0x%02X%02X%02X" % rgb for rgb in palette))
                header.write(f"\n}};\nSTATIC CONST UINT8 {name}Runs[] = {{\n")
                for i in range(0, len(data), 16):
                    header.write("  " + ", ".join(map(str, data[i:i + 16])) + ",\n")
                header.write(f"}};\nSTATIC VOID {name}Draw(UINT32 *Fb, UINTN Width, UINTN Height)\n{{\n"
                             f"  Pad2SplashDrawRuns(Fb, Width, Height, {name}Colors, {name}Runs);\n}}\n")
            header.write("#endif\n")
        print(f"{sum(len(data) + 4 * len(palette) for _, palette, data in images)} "
              f"encoded bytes; {args.header.stat().st_size} header bytes")
    except (ValueError, OSError, Image.DecompressionBombError) as exc:
        parser.exit(1, f"{parser.prog}: {exc}\n")


if __name__ == "__main__":
    main()
