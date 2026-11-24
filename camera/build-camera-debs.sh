#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Camera userspace for caihong (docs/research/2026-10-26-camera.md, stage 3):
#  1. libcamera 0.7.1 from trixie-backports + patches/ (SC820CS/SC1320CS sensor helpers),
#     local version +caihong1. 0.7 brings the soft IPA colour matrix (Ccm) that 0.4 lacks.
#  2. trixie's PipeWire 1.4.2 rebuilt against it (+caihong1), for libspa-0.2-libcamera: the
#     plugin links libcamera's ABI. The audio stack stays at trixie's version.
# Native arm64 container on an Apple Silicon Mac; sources from deb.debian.org (deb-src, signed).
#   build-camera-debs.sh OUTDIR   -> OUTDIR/libcamera/*.deb, OUTDIR/pipewire/*.deb
# OSILVFE=<commit> builds github.com/Osilvfe/libcamera at that commit instead (0.7.2 + their soft
# ISP work: AWB curve, lens shading, AGC convergence, denoise, focus; it already has the sensor
# helpers and installs its own sc820cs/sc1320cs tuning), with Debian's packaging. Use 66fe661:
# later commits make qcom-camss require their hardware-ISP path. patches-osilvfe/ go on top
# (0003-0008: their BPS converter path, opt-in, docs/research/2026-10-26-camera-hw-isp-stage3.md);
# CAIHONG_REV=n sets the local revision (0caihongN).
# LIBCAMERA_ONLY=1 skips the unchanged PipeWire rebuild for ABI-compatible changes.
set -euo pipefail
OSILVFE=${OSILVFE:-}
OUT=$(cd "${1:?OUTDIR}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)   # linux/camera
docker run --rm --platform linux/arm64 -v "$OUT":/out -v "$HERE/patches":/patches:ro -v "$HERE/pipewire-patches":/pw-patches:ro -v "$HERE/patches-osilvfe":/osil-patches:ro -e OSILVFE="$OSILVFE" -e CAIHONG_REV="${CAIHONG_REV:-1}" debian:trixie bash -euxc '
  sed -i "s/^Types: deb\$/Types: deb deb-src/; s/^Suites: trixie trixie-updates\$/Suites: trixie trixie-updates trixie-backports/" \
    /etc/apt/sources.list.d/debian.sources
  apt-get update -qq
  apt-get install -y -qq --no-install-recommends dpkg-dev devscripts quilt >/dev/null
  export DEB_BUILD_OPTIONS="nocheck nodoc parallel=$(nproc)" DEBFULLNAME=caihong-boot DEBEMAIL=caihong@localhost
  mkdir -p /build/libcamera /build/pipewire /out/libcamera /out/pipewire
  cd /build/libcamera
  if ls /out/libcamera/libcamera-dev_*.deb >/dev/null 2>&1; then
    echo "libcamera debs already in OUTDIR, skipping"; cp /out/libcamera/*.deb /build/libcamera/; mkdir -p x; cd x
  else
  apt-get source -qq -t trixie-backports libcamera
  cd libcamera-*/
  if [ -n "$OSILVFE" ]; then
    apt-get install -y -qq --no-install-recommends curl ca-certificates >/dev/null
    find . -mindepth 1 -maxdepth 1 ! -name debian -exec rm -rf {} +
    curl -fsSL "https://codeload.github.com/Osilvfe/libcamera/tar.gz/$OSILVFE" | tar -xz --strip-components=1
    for p in /osil-patches/0*.patch; do cp "$p" debian/patches/caihong-$(basename "$p"); echo caihong-$(basename "$p") >> debian/patches/series; done
    QUILT_PATCHES=debian/patches quilt push -a && QUILT_PATCHES=debian/patches quilt pop -a
    dch -v "0.7.2+osilvfe.${OSILVFE:0:7}-0caihong${CAIHONG_REV:-1}" "Osilvfe/libcamera caihong-camera at $OSILVFE (soft ISP tuning for caihong)"
  else
  for p in /patches/0*.patch; do cp "$p" debian/patches/caihong-$(basename "$p"); echo caihong-$(basename "$p") >> debian/patches/series; done
  QUILT_PATCHES=debian/patches quilt push -a && QUILT_PATCHES=debian/patches quilt pop -a
  dch --local +caihong "SC820CS/SC1320CS camera sensor helpers (Osilvfe)"
  fi
  apt-get build-dep -y -qq -t trixie-backports . >/dev/null
  dpkg-buildpackage -b -uc -us >/build/libcamera.log 2>&1 || { tail -50 /build/libcamera.log; exit 1; }
  cp ../*.deb /out/libcamera/
  fi
'
if [ "${LIBCAMERA_ONLY:-0}" = 1 ]; then
  ls -l "$OUT"/libcamera/*.deb
  exit 0
fi
# PipeWire in a fresh container: one that had libcamera's trixie-backports build-deps built a
# pipewire-alsa needing libasound2 1.2.15, which trixie does not have.
docker run --rm --platform linux/arm64 -v "$OUT":/out -v "$HERE/pipewire-patches":/pw-patches:ro debian:trixie bash -euxc '
  sed -i "s/^Types: deb\$/Types: deb deb-src/" /etc/apt/sources.list.d/debian.sources
  apt-get update -qq
  apt-get install -y -qq --no-install-recommends dpkg-dev devscripts quilt >/dev/null
  export DEB_BUILD_OPTIONS="nocheck nodoc parallel=$(nproc)" DEBFULLNAME=caihong-boot DEBEMAIL=caihong@localhost
  mkdir -p /build/libcamera/x /build/pipewire /out/pipewire
  cd /build/libcamera/x
  cp /out/libcamera/*.deb ..
  apt-get install -y -qq ../libcamera-dev_*.deb ../libcamera0.7_*.deb ../libcamera-ipa_*.deb >/dev/null 2>&1 || \
    apt-get install -y -qq $(ls ../libcamera-dev_*.deb ../libcamera0*.deb ../libcamera-ipa_*.deb) >/dev/null
  cd /build/pipewire
  apt-get source -qq pipewire/trixie
  cd pipewire-*/
  for p in /pw-patches/0*.patch; do cp "$p" debian/patches/caihong-$(basename "$p"); echo caihong-$(basename "$p") >> debian/patches/series; done
  QUILT_PATCHES=debian/patches quilt push -a && QUILT_PATCHES=debian/patches quilt pop -a
  dch --local +caihong "Rebuilt against libcamera 0.7.1 (libspa-0.2-libcamera), with its API changes"
  apt-get build-dep -y -qq . >/dev/null   # no -t: it fights trixie-security versions
  dpkg-buildpackage -b -uc -us >/build/pipewire.log 2>&1 || { tail -50 /build/pipewire.log; exit 1; }
  cp ../*.deb /out/pipewire/
'
ls -l "$OUT"/libcamera/*.deb "$OUT"/pipewire/*.deb
