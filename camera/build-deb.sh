#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the unified caihong-camera Debian arm64 package (hardware-ISP + AF
# libcamera, GPU camera app, ISP/ANR profiles, and systemd/PipeWire runtime).
#
# Usage:
#   bash camera/build-deb.sh [OUTDIR]
set -euo pipefail

OSILVFE_COMMIT=66fe661
OSILVFE_SHA256=be67a2c5b5f78c42edd1642313af3baabca2ab629cfad615b6740d5cdc35a744
PKG_VERSION=${PKG_VERSION:-0.4-1}

if [ "${1:-}" != --inside ]; then
  ROOT=$(cd "$(dirname "$0")/.." && pwd)
  OUT=${1:-$ROOT/out/packages/camera}
  CACHE=${CAMERA_DOWNLOAD_CACHE:-$ROOT/out/downloads}
  mkdir -p "$OUT" "$CACHE"
  OUT=$(cd "$OUT" && pwd)
  CACHE=$(cd "$CACHE" && pwd)

  if [ ! -f "$ROOT/blobs/camera/anr-model-0.bin" ] || [ ! -f "$ROOT/blobs/camera/ipe-scale-1080-720.bin" ]; then
    echo "Missing ISP/ANR blobs in $ROOT/blobs/camera/ — run extraction first." >&2
    exit 1
  fi

  IMG=caihong-camera-builder:trixie
  docker build --platform linux/arm64 -t "$IMG" -f "$ROOT/camera/Dockerfile" "$ROOT/camera"
  docker run --rm --platform linux/arm64 \
    -v "$ROOT:/repo:ro" \
    -v "$OUT:/output" \
    -v "$CACHE:/downloads" \
    -e "PKG_VERSION=$PKG_VERSION" \
    -e "JOBS=${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu)}" \
    "$IMG" bash /repo/camera/build-deb.sh --inside
  ls -lh "$OUT"/caihong-camera_*.deb
  exit 0
fi

WORK=$(mktemp -d /work/caihong-camera.XXXXXX)
trap 'rm -rf "$WORK"' EXIT

TARBALL=/downloads/libcamera-${OSILVFE_COMMIT}.tar.gz
if [ ! -f "$TARBALL" ]; then
  curl -fsSL "https://codeload.github.com/Osilvfe/libcamera/tar.gz/${OSILVFE_COMMIT}" -o "${TARBALL}.tmp"
  mv "${TARBALL}.tmp" "$TARBALL"
fi
echo "${OSILVFE_SHA256}  ${TARBALL}" | sha256sum -c -

mkdir -p "$WORK/src"
tar -xzf "$TARBALL" -C "$WORK/src" --strip-components=1
patch -d "$WORK/src" -p1 < /repo/camera/libcamera-caihong.patch
patch -d "$WORK/src" -p1 < /repo/camera/patches/0002-af-profile-optional-unit-guards.patch
patch -d "$WORK/src" -p1 < /repo/camera/patches/0003-simple-smooth-hardware-ae-awb.patch
patch -d "$WORK/src" -p1 < /repo/camera/patches/0004-af-responsive-vcm-and-search.patch

meson setup "$WORK/build" "$WORK/src" \
  --prefix=/opt/caihong-camera \
  --libdir=lib \
  -Dpipelines=simple \
  -Dipas=simple \
  -Dv4l2=true \
  -Dpycamera=enabled \
  -Dcam=enabled \
  -Dcam-jpeg=disabled \
  -Dcam-output-kms=disabled \
  -Dcam-output-sdl2=disabled \
  -Dapps-output-dng=disabled \
  -Ddocumentation=disabled \
  -Dgstreamer=disabled \
  -Dlc-compliance=disabled \
  -Dlibdw=disabled \
  -Dlibunwind=disabled \
  -Dbuildtype=debugoptimized

ninja -C "$WORK/build" -j"${JOBS:-4}"

STAGE=$WORK/pkg
DESTDIR="$STAGE" meson install -C "$WORK/build" --no-rebuild

# Core hardware-ISP + AF + PipeWire runtime package (desktop/app-agnostic:
# works out of the box with GNOME Snapshot, Firefox/Chromium WebRTC, OBS, etc.)
install -d -m 755 "$STAGE/opt/caihong-camera/bin" \
  "$STAGE/opt/caihong-camera/libexec" "$STAGE/opt/caihong-camera/share/caihong-anr" \
  "$STAGE/usr/lib/firmware/qcom/sm8650" "$STAGE/etc/caihong-camera" \
  "$STAGE/usr/lib/systemd/system" \
  "$STAGE/usr/lib/systemd/user/pipewire.service.d" \
  "$STAGE/usr/lib/systemd/user/wireplumber.service.d" "$STAGE/DEBIAN"

install -m 755 /repo/camera/runtime/caihong-camera-run "$STAGE/opt/caihong-camera/bin/caihong-camera-run"
install -m 755 /repo/camera/runtime/configure_runtime.py "$STAGE/opt/caihong-camera/libexec/configure_runtime.py"
install -m 644 /repo/camera/runtime/camera.env "$STAGE/opt/caihong-camera/camera.env"
install -m 644 /repo/camera/af-profile-default.json "$STAGE/etc/caihong-camera/af-profile.json"
install -m 644 /repo/camera/runtime/caihong-camera-runtime.service "$STAGE/usr/lib/systemd/system/caihong-camera-runtime.service"
install -m 644 /repo/camera/runtime/50-caihong-camera.conf "$STAGE/usr/lib/systemd/user/pipewire.service.d/50-caihong-camera.conf"
install -m 644 /repo/camera/runtime/50-caihong-camera.conf "$STAGE/usr/lib/systemd/user/wireplumber.service.d/50-caihong-camera.conf"

# ANR assets (14 files) + kernel ISP firmware profiles (13 files)
for f in anr-model-0.bin anr-model-1.bin front-anr-model-0.bin front-anr-model-1.bin \
         front-bps-abf.bin front-ife-abf.bin rear-bps-abf.bin rear-ife-abf.bin \
         ife-video-1080.bin ife-video-4k.bin \
         ipe-anr-preview-1080.bin ipe-anr-preview-4k.bin \
         ipe-anr-recording-1080.bin ipe-anr-recording-4k.bin; do
  install -m 644 "/repo/blobs/camera/$f" "$STAGE/opt/caihong-camera/share/caihong-anr/$f"
done

for f in ife-front-video-1080.bin ipe-front-video-1080.bin \
         ipe-anr-front-preview-1080.bin ipe-anr-front-recording-1080.bin \
         ipe-scale-1080-720.bin ipe-video-1080.bin ipe-video-4k.bin \
         ife-video-1080.bin ife-video-4k.bin \
         ipe-anr-preview-1080.bin ipe-anr-preview-4k.bin \
         ipe-anr-recording-1080.bin ipe-anr-recording-4k.bin; do
  install -m 644 "/repo/blobs/camera/$f" "$STAGE/usr/lib/firmware/qcom/sm8650/$f"
done

cat > "$STAGE/DEBIAN/control" <<EOF
Package: caihong-camera
Version: ${PKG_VERSION}
Architecture: arm64
Maintainer: Conasg <hello@conasg.com>
Depends: python3 (>= 3.13), python3 (<< 3.14), libc6, libgcc-s1, libstdc++6, libgnutls30t64, libudev1, libyaml-0-2
Suggests: gnome-snapshot, caihong-camera-app (= ${PKG_VERSION})
Description: OnePlus Pad 2 hardware-ISP + autofocus camera runtime
 Unified libcamera (hardware IFE/IPE/BPS ISP, smooth AE/AWB, continuous
 autofocus), ISP/ANR firmware profiles, and PipeWire/WirePlumber desktop
 integration for the OnePlus Pad 2 (caihong). Works with standard camera
 applications such as GNOME Snapshot, browsers, and PipeWire clients.
EOF

cat > "$STAGE/DEBIAN/conffiles" <<'EOF'
/etc/caihong-camera/af-profile.json
EOF

install -m 755 /repo/camera/runtime/postinst "$STAGE/DEBIAN/postinst"
install -m 755 /repo/camera/runtime/prerm "$STAGE/DEBIAN/prerm"

OUTDEB="/output/caihong-camera_${PKG_VERSION}_arm64.deb"
dpkg-deb --build --root-owner-group "$STAGE" "$OUTDEB"

# Optional standalone GTK4 camera app (not required for GNOME Snapshot / PipeWire)
APPSTAGE=$WORK/pkg-app
install -d -m 755 "$APPSTAGE/opt/caihong-camera/app" "$APPSTAGE/opt/caihong-camera/bin" \
  "$APPSTAGE/usr/share/applications" "$APPSTAGE/DEBIAN"
install -m 644 /repo/apps/caihong-camera/*.py "$APPSTAGE/opt/caihong-camera/app/"
install -m 755 /repo/camera/runtime/caihong-camera "$APPSTAGE/opt/caihong-camera/bin/caihong-camera"
install -m 644 /repo/camera/runtime/org.caihong.Camera.desktop "$APPSTAGE/usr/share/applications/org.caihong.Camera.desktop"

cat > "$APPSTAGE/DEBIAN/control" <<EOF
Package: caihong-camera-app
Version: ${PKG_VERSION}
Architecture: arm64
Maintainer: Conasg <hello@conasg.com>
Depends: caihong-camera (= ${PKG_VERSION}), python3-gi, gir1.2-gtk-4.0, gir1.2-gstreamer-1.0, gir1.2-gst-plugins-base-1.0, gstreamer1.0-plugins-base, gstreamer1.0-plugins-good, gstreamer1.0-tools, libegl1, libgles2
Replaces: caihong-camera (<< 0.4-1)
Breaks: caihong-camera (<< 0.4-1)
Description: Optional GTK4 camera app for OnePlus Pad 2
 Optional GPU preview/recording app using the caihong-camera hardware-ISP
 runtime. Standard PipeWire apps (GNOME Snapshot, browsers) do not require
 this package.
EOF

OUTAPPDEB="/output/caihong-camera-app_${PKG_VERSION}_arm64.deb"
dpkg-deb --build --root-owner-group "$APPSTAGE" "$OUTAPPDEB"
dpkg-deb -I "$OUTDEB"
