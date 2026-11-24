#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DRAFT, not run. Rebuild Debian trixie's gst-plugins-good1.0 (1.26.2) with the two upstream
# v4l2object fixes in gstreamer/ (bt2100-pq colorimetry probing, any colorimetry on coded
# OUTPUT caps), so that v4l2vp9dec/v4l2h265dec accept HDR streams instead of decodebin3
# falling back to software. docs/research/2026-10-26-hdr.md, work item V1.
# Native arm64 container on an Apple Silicon Mac; sources come from deb.debian.org (deb-src,
# signed by the archive key in the image).
#   build-gst-good.sh OUTDIR     -> OUTDIR/*.deb
# On the tablet, install only the packages that are already installed, together:
#   apt-get install ./gstreamer1.0-plugins-good_*.deb ./libgstreamer-plugins-good1.0-0_*.deb ...
# The local version (+caihong1) is above Debian's; a later Debian security update replaces it,
# which drops the fixes again (re-run this script, or pin).
set -euo pipefail
OUT=$(cd "${1:?OUTDIR}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)   # linux/gstreamer
docker run --rm --platform linux/arm64 -v "$OUT":/out -v "$HERE/patches":/patches:ro debian:trixie bash -euxc '
  sed -i "s/^Types: deb\$/Types: deb deb-src/" /etc/apt/sources.list.d/debian.sources
  apt-get update -qq
  apt-get install -y -qq --no-install-recommends dpkg-dev devscripts quilt >/dev/null
  mkdir /build && cd /build
  apt-get source -qq gst-plugins-good1.0
  cd gst-plugins-good1.0-*/
  # The upstream patches are against the monorepo; strip "subprojects/gst-plugins-good/".
  for p in /patches/0*.patch; do
    n=caihong-$(basename "$p")
    sed -e "s#^\(---\|+++\) \([ab]\)/subprojects/gst-plugins-good/#\1 \2/#" "$p" > debian/patches/$n
    echo $n >> debian/patches/series
  done
  QUILT_PATCHES=debian/patches quilt push -a
  QUILT_PATCHES=debian/patches quilt pop -a
  dch --local +caihong "v4l2object: bt2100-pq colorimetry, any colorimetry on coded OUTPUT caps (upstream 1f5dbbbd0b35, 49bbe171812b)"
  apt-get build-dep -y -qq . >/dev/null
  DEB_BUILD_OPTIONS="nocheck nodoc parallel=$(nproc)" dpkg-buildpackage -b -uc -us
  cp ../*.deb /out/
'
ls -l "$OUT"/*.deb
