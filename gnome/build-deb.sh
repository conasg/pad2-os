#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build a patched Debian Trixie ARM64 package from a gnome/<name>/ directory.
#
# Usage:
#   bash gnome/build-deb.sh gnome/mutter [OUTDIR]
#   bash gnome/build-deb.sh gnome/power  [OUTDIR]
#   bash gnome/build-deb.sh gnome/shell  [OUTDIR]
#   bash gnome/build-deb.sh gnome/settings [OUTDIR]
set -euo pipefail

PKG_DIR=$(cd "${1:?usage: build-deb.sh PKG_DIR [OUTDIR]}" && pwd)
# shellcheck source=/dev/null
source "$PKG_DIR/package.conf"

if [ "${2:-}" != --inside ]; then
  ROOT=$(cd "$(dirname "$0")/.." && pwd)
  OUT=${2:-$ROOT/out/packages/$SOURCE}
  mkdir -p "$OUT"
  OUT=$(cd "$OUT" && pwd)
  IMAGE="caihong-deb-builder-${SOURCE}:trixie"
  docker build --platform linux/arm64 -t "$IMAGE" \
    --build-arg "SOURCE=$SOURCE" \
    -f "$ROOT/gnome/Dockerfile.trixie" "$ROOT/gnome"
  docker run --rm --platform linux/arm64 \
    -e "JOBS=${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu)}" \
    -e "DEB_BUILD_OPTIONS=${DEB_BUILD_OPTIONS:-}" \
    -v "$ROOT/gnome:/gnome:ro" \
    -v "$PKG_DIR:/pkg:ro" \
    -v "$OUT:/output" \
    "$IMAGE" bash /gnome/build-deb.sh /pkg --inside
  exit 0
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

apt-get update -qq
apt-get source "$SOURCE"
src=$(find . -maxdepth 1 -mindepth 1 -type d -name "${SOURCE}-*" | head -n 1)
[ -n "$src" ] || { echo "Unpacked source directory not found for $SOURCE" >&2; exit 1; }
cd "$src"

for patch in /pkg/patches/*.patch; do
  [ -f "$patch" ] || continue
  name=$(basename "$patch")
  install -m 644 "$patch" "debian/patches/$name"
  printf '%s\n' "$name" >> debian/patches/series
done

dpkg-source --before-build .

cur_ver=$(dpkg-parsechangelog -S Version)
new_ver="${cur_ver}+caihong1"
{
  printf '%s (%s) trixie; urgency=medium\n\n' "$SOURCE" "$new_ver"
  printf '  * %s\n\n' "$CHANGELOG_NOTE"
  printf ' -- Caihong Linux <caihong@localhost>  %s\n\n' "$(date -R)"
  cat debian/changelog
} > debian/changelog.new
mv debian/changelog.new debian/changelog

DEB_BUILD_OPTIONS="${DEB_BUILD_OPTIONS:-nocheck}" dpkg-buildpackage -b --no-sign -j"${JOBS:-6}"

shopt -s nullglob
for deb in ../*.deb; do
  case "$(basename "$deb")" in
    *-dbgsym_*|*-doc_*|*-dev_*|*-tests_*|libmutter-test-*) continue ;;
  esac
  install -m 644 "$deb" /output/
done
(cd /output && sha256sum *.deb > SHA256SUMS)
echo "Built $(ls -1 /output/*.deb | wc -l) package(s) for $SOURCE ($new_ver)"
