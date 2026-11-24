#!/usr/bin/env bash
# Rebuild the explicit-blank and ambient-smoothing packages from pinned source.
set -euo pipefail
if [ "${1:-}" != --inside ]; then
  cd "$(dirname "$0")/.."
  out=${1:-build/repro/desktop}
  mkdir -p "$out" build/repro-downloads
  out=$(cd "$out" && pwd)
  docker build --platform linux/arm64 -t caihong-desktop-builder -f repro/desktop/Dockerfile .
  docker run --rm --platform linux/arm64 -v "$PWD:/repo:ro" \
    -v "$out:/output" -v "$PWD/build/repro-downloads:/downloads" \
    -v "$PWD/linux/rootfs/gnome-power:/patches:ro" \
    -v "$PWD/linux/rootfs/powerkey:/powerkey:ro" \
    caihong-desktop-builder bash /repo/repro/build-desktop.sh --inside
  exit
fi
work=$(mktemp -d /work/caihong-desktop.XXXXXX)
trap 'rm -rf "$work"' EXIT
python3 /repo/repro/source.py desktop --cache /downloads --output "$work/src"
cd "$work/src"
patch -R -p1 --batch --fuzz=0 < /patches/ambient-brightness-transitions.patch
meson setup _build --prefix=/usr --libdir=lib -Dbuildtype=debugoptimized
ninja -C _build -j"${JOBS:-4}"
sh /patches/package.sh "$work/src" /output
patch -p1 --batch --fuzz=0 < /patches/ambient-brightness-transitions.patch
ninja -C _build -j"${JOBS:-4}"
meson install -C _build --no-rebuild --destdir "$work/installed"
strip --strip-unneeded "$work/installed/usr/libexec/gsd-power"
sh /patches/package-ambient.sh "$work/installed/usr/libexec/gsd-power" "$work/src" /output
