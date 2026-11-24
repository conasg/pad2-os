#!/usr/bin/env bash
# Render the firmware's Shelf menu on the host from the real drawing code
# (storage/Pad2ManagedMenu.h, Shelf section) into PNGs, to compare with
# menu-prototypes.html before a firmware build.   bash design/render-shelf.sh OUTDIR
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=${1:?output directory}; mkdir -p "$OUT"
python3 -I - "$OUT" <<'PY'
import sys
from pathlib import Path
s = Path('storage/Pad2ManagedMenu.h').read_text()
a = s.index('/* ---- Shelf layout'); b = s.index('STATIC UINT32 *Pad2ManagedTarget(')
start = s.index('STATIC VOID Pad2ShelfStarting(')
end = s.index('\n}', start) + 2
starting = s[start:end].replace('(UINT32 *)(UINTN)0xD5100000', 'PAD2_SHELF_LIVE')
Path(sys.argv[1], 'shelf-part.h').write_text(s[a:b] + starting + '\n')
PY
compile_shelf() {
  cc -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter -Wno-sign-compare \
    -I. -Istorage -I"$OUT" "$@" design/test-shelf-render.c
}
compile_shelf -o "$OUT/shelf"
(cd "$OUT" && ./shelf countdown.ppm unavailable.ppm pages.ppm starting.ppm busy.ppm usb.ppm hint.ppm efi.ppm)
compile_shelf -DPAD2_ONEPLUS_SPLASH=1 -o "$OUT/shelf-splash"
(cd "$OUT" && ./shelf-splash splash-android.ppm splash-linux.ppm efi-splash.ppm && cmp efi.ppm efi-splash.ppm && rm efi.ppm efi-splash.ppm)
for f in countdown unavailable pages starting busy usb hint; do magick "$OUT/$f.ppm" -resize 25% "$OUT/$f.png"; rm "$OUT/$f.ppm"; done
for f in splash-android splash-linux; do magick "$OUT/$f.ppm" "$OUT/$f.png"; rm "$OUT/$f.ppm"; done
echo "wrote $OUT/{countdown,unavailable,pages,starting,busy,usb,hint,splash-android,splash-linux}.png"
