#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the Caihong variant of Debian's GNOME Settings for ARM64.
set -euo pipefail
cd "$(dirname "$0")/.."

if [[ ${1:-} != --inside ]]; then
  output=${1:-build/repro/gnome-settings}
  mkdir -p "$output"
  output=$(cd "$output" && pwd)
  docker build --platform linux/arm64 -t caihong-gnome-settings-builder:trixie \
    -f linux/rootfs/gnome-settings/Dockerfile .
  docker run --rm --platform linux/arm64 -v "$PWD:/repo:ro" -v "$output:/output" \
    caihong-gnome-settings-builder:trixie bash /repo/repro/build-gnome-settings.sh --inside
  exit
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
base=https://deb.debian.org/debian/pool/main/g/gnome-control-center
version=48.4-1~deb13u1
source=gnome-control-center
for suffix in "_${version}.dsc" "_${version}.debian.tar.xz" "_48.4.orig.tar.xz"; do
  file="$source$suffix"
  if [[ -f /output/source/$file ]]; then
    cp "/output/source/$file" .
  else
    curl --fail --silent --show-error --location "$base/$file" --output "$file"
  fi
done
sha256sum -c <<'SUMS'
846e2e551fa3badd65b20500f0e83b86320fbe61b4a32de996cb5f6088db5eac  gnome-control-center_48.4-1~deb13u1.dsc
99575c297d81109c0d8ee83f8e0c5a0ac05433ff08f21513245bff0084df567d  gnome-control-center_48.4-1~deb13u1.debian.tar.xz
2a20eee6e05c8d3addaeefa524dce1ee9f88a77d838e3fd1edef3c0c2e467ad2  gnome-control-center_48.4.orig.tar.xz
SUMS

dpkg-source --no-check -x "${source}_${version}.dsc" src
cd src
install -m 644 /repo/linux/rootfs/gnome-settings/caihong-settings.patch debian/patches/
printf '%s\n' caihong-settings.patch >> debian/patches/series
dpkg-source --before-build .
{
  printf '%s (1:%s+caihong1) trixie; urgency=medium\n\n' "$source" "$version"
  printf '  * Integrate processor identification, battery details and default boot system.\n\n'
  printf ' -- Caihong Linux <caihong@localhost>  Sun, 22 Nov 2026 00:00:00 +0000\n\n'
  cat debian/changelog
} > debian/changelog.new
mv debian/changelog.new debian/changelog

dpkg-buildpackage -b --no-sign -j"${JOBS:-6}"
install -m 644 ../gnome-control-center_"${version}+caihong1"_arm64.deb \
  ../gnome-control-center-data_"${version}+caihong1"_all.deb /output/
