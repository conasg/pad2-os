#!/bin/sh
set -eu
mkdir -p /install
meson setup /out /src --prefix=/opt/caihong-camera-af-probe --libdir=lib -Dpipelines=simple -Dipas=simple -Dv4l2=true -Dcam=enabled -Dcam-jpeg=disabled -Dcam-output-kms=disabled -Dcam-output-sdl2=disabled -Dapps-output-dng=disabled -Ddocumentation=disabled -Dgstreamer=disabled -Dlc-compliance=disabled -Dlibdw=disabled -Dlibunwind=disabled -Dbuildtype=debugoptimized > /install/setup.log 2>&1
ninja -C /out -j8 > /install/build.log 2>&1
DESTDIR=/install/root meson install -C /out --no-rebuild > /install/install.log 2>&1
