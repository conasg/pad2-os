#!/usr/bin/env bash
# Rebuild both private camera libraries and their source-owned package files.
set -euo pipefail
if [ "${1:-}" != --inside ]; then
  cd "$(dirname "$0")/.."
  out=${1:-build/repro/camera}
  mkdir -p "$out" build/repro-downloads
  out=$(cd "$out" && pwd)
  test ! -e "$out/camera-base" || { echo 'Use a new output directory' >&2; exit 1; }
  docker build --platform linux/arm64 -t caihong-camera-builder -f repro/camera/Dockerfile .
  docker run --rm --platform linux/arm64 -v "$PWD:/repo:ro" \
    -v "$out:/output" -v "$PWD/build/repro-downloads:/downloads" \
    caihong-camera-builder bash /repo/repro/build-camera.sh --inside
  exit
fi
for component in camera-base camera; do
  work=$(mktemp -d /work/caihong-camera.XXXXXX)
  python3 /repo/repro/source.py "$component" --cache /downloads --output "$work/src"
  prefix=/opt/caihong-camera
  [ "$component" = camera-base ] || prefix=/opt/caihong-camera-af-probe
  meson setup "$work/out" "$work/src" --prefix="$prefix" --libdir=lib \
    -Dpipelines=simple -Dipas=simple -Dv4l2=true -Dcam=enabled \
    -Dcam-jpeg=disabled -Dcam-output-kms=disabled -Dcam-output-sdl2=disabled \
    -Dapps-output-dng=disabled -Ddocumentation=disabled -Dgstreamer=disabled \
    -Dlc-compliance=disabled -Dlibdw=disabled -Dlibunwind=disabled -Dbuildtype=debugoptimized
  ninja -C "$work/out" -j"${JOBS:-4}"
  DESTDIR="/output/$component" meson install -C "$work/out" --no-rebuild
  cp -a "/repo/repro/$component/package/." "/output/$component/"
  # Exact historical library/module guards intentionally remain. For a new
  # build or tablet, bind the AF profile using bind-autofocus.py before packaging.
  if [ "$component" = camera-base ]; then
    dpkg-deb --build --root-owner-group "/output/$component" /output/caihong-camera.deb
  fi
  rm -rf "$work"
done
echo 'Base package rebuilt. AF source/staging retained; bind per-unit calibration before packaging.'
