#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DRAFT (docs/research/2026-10-26-sensors.md), meant for linux/sensors/build-sensor-debs.sh.
# Builds the userspace for the ADSP sensor hub as Debian 13 arm64 packages:
#   caihong-fastrpc   libadsprpc + libadsp_default_listener (qualcomm/fastrpc, BSD-3-Clause)
#   caihong-libssc    libssc + ssccli (GPL-3.0-or-later)
#   iio-sensor-proxy  3.9 with SSC support + skrimix's early-claim patch (GPL-2.0-or-later);
#                     version 3.9-0caihong1 replaces trixie's 3.7-3 (built without SSC)
#   caihong-sensors   the listener, its unit, udev rule, proxy drop-in, OEM sensor files
#                     (build/sensors-data from collect-sensor-files.sh) and this unit's
#                     registry seed (build/unit/sensors, not in git)
# Sources are fetched from upstream and checked against the same SHA-512 sums Alpine and
# skrimix pin. Runs in a debian:trixie arm64 container, no privileges:
#   docker run --rm --platform linux/arm64 -v "$PWD:/src:ro" -v "$PWD/build/sensors-debs:/out" \
#     debian:trixie bash /src/linux/sensors/build-sensor-debs.sh /out /src
set -euo pipefail
OUT=$1; SRC=$2
D=${DRAFT_DIR:-$SRC/cli/caihong-sensors}    # this directory (unit, rule, patch, listener)
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends ca-certificates curl patch dpkg-dev \
  build-essential pkgconf autoconf automake libtool libyaml-dev libbsd-dev \
  meson ninja-build libglib2.0-dev libqmi-glib-dev libprotobuf-c-dev protobuf-c-compiler \
  protobuf-compiler python3-dev python3-protobuf python3-gi libqrtr-dev \
  libgudev-1.0-dev libpolkit-gobject-1-dev systemd-dev udev >/dev/null

W=/tmp/sensors; rm -rf $W; mkdir -p $W/dl
fetch() { # url name sha512
  curl -sfL -o "$W/dl/$2" "$1"
  echo "$3  $W/dl/$2" | sha512sum -c --quiet -
  mkdir -p "$W/src/$2" && tar xzf "$W/dl/$2" -C "$W/src/$2" --strip-components=1
}
FASTRPC=d247519650fe5cb16de6c78edaa95bcc4be25073
fetch https://github.com/qualcomm/fastrpc/archive/$FASTRPC.tar.gz fastrpc \
  dd0621a9f70cc25e8c5168cdc05b2404c0312c2c6be4292827b02f9c7f944cb32d1247892068eda3805f4afbf177612a9bba25d46f1fe7cf84b0694df416f2a0
fetch https://codeberg.org/DylanVanAssche/libssc/archive/v0.4.4.tar.gz libssc \
  9240970f6a70f4900ef2d8fad337dac815ea2602b3b395943326fb086f59d24dcf59b76bdbc6014ebd3c450eaad5393465ca038c165845ffe99bf8e282a5c170
fetch https://gitlab.freedesktop.org/hadess/iio-sensor-proxy/-/archive/3.9/iio-sensor-proxy-3.9.tar.gz isp \
  a89c842f8db2a1a36c1c7c990434bb57fd905224459170cba2ec56e79f1272acc4cac4221937704d5e9247f957d86fde716d25e2d1ccb80d88fa643b47edfda6

LIBDIR=/usr/lib/aarch64-linux-gnu
P=$W/pkg; mkdir -p $P

# --- fastrpc: only the ADSP libraries (skrimix main/fastrpc): the upstream daemons
# retry forever and their udev rules would start every PD, including the audio PD
cd $W/src/fastrpc
autoreconf -if >/dev/null 2>&1
./configure -q --prefix=/usr --libdir=$LIBDIR --disable-static
make -s -C src libadsprpc.la libadsp_default_listener.la
for d in $P/fastrpc /; do
  make -s -C src DESTDIR=$d lib_LTLIBRARIES="libadsprpc.la libadsp_default_listener.la" install-libLTLIBRARIES
done
make -s -C inc install                       # headers: build container only
rm -f $P/fastrpc$LIBDIR/*.la
install -Dm644 LICENSE.txt $P/fastrpc/usr/share/doc/caihong-fastrpc/copyright

# --- libssc
cd $W/src/libssc
meson setup build --prefix=/usr --libdir=lib/aarch64-linux-gnu --buildtype=release -Db_lto=true > $W/log.txt || { tail -40 $W/log.txt; exit 1; }
meson compile -C build > $W/log.txt || { tail -40 $W/log.txt; exit 1; }
meson test -q -C build --print-errorlogs || echo "warning: libssc tests failed (mock DSP)" >&2
DESTDIR=$P/libssc meson install -q --no-rebuild -C build
meson install -q --no-rebuild -C build       # for iio-sensor-proxy's build
rm -rf $P/libssc/usr/include $P/libssc$LIBDIR/pkgconfig $P/libssc/usr/share/gir-1.0
install -Dm644 LICENSE $P/libssc/usr/share/doc/caihong-libssc/copyright

# --- iio-sensor-proxy 3.9 with SSC
cd $W/src/isp
patch -p1 -s < $D/iio-sensor-proxy-start-polling-for-early-claims.patch
meson setup build --prefix=/usr --libexecdir=libexec --buildtype=release -Db_lto=true \
  -Dssc-support=enabled -Dsystemdsystemunitdir=/usr/lib/systemd/system \
  -Dudevrulesdir=/usr/lib/udev/rules.d > $W/log.txt || { tail -40 $W/log.txt; exit 1; }
meson compile -C build > $W/log.txt || { tail -40 $W/log.txt; exit 1; }
DESTDIR=$P/isp meson install -q --no-rebuild -C build
install -Dm644 COPYING $P/isp/usr/share/doc/iio-sensor-proxy/copyright

# --- caihong-sensors: listener, system integration, data
C=$P/caihong
gcc -O2 -Wall -Wextra -Werror -o $W/caihong-sensors $D/caihong-sensors.c -ladsp_default_listener
install -Dm755 $W/caihong-sensors $C/usr/libexec/caihong-sensors
install -Dm644 $D/caihong-sensors.service $C/usr/lib/systemd/system/caihong-sensors.service
install -Dm644 $D/81-caihong-sensors.rules $C/usr/lib/udev/rules.d/81-caihong-sensors.rules
install -Dm644 $D/iio-sensor-proxy-10-caihong.conf \
  $C/usr/lib/systemd/system/iio-sensor-proxy.service.d/10-caihong.conf
mkdir -p $C/usr/share/caihong/sensors
cp -a $SRC/blobs/sensors/. $C/usr/share/caihong/sensors/
rm -f $C/usr/share/caihong/sensors/.gitkeep
# registry seed: copied to /var/lib/caihong-persist/sensors once (postinst), never overwritten,
# so the ADSP's own updates (gyro calibration) survive package upgrades
if [ -d "$SRC/blobs/unit/sensors/registry" ]; then
  mkdir -p $C/usr/share/caihong/sensors-seed
  cp -a $SRC/blobs/unit/sensors/registry $C/usr/share/caihong/sensors-seed/
fi

# --- packages
deb() { # dir name version depends description [extra control lines]
  mkdir -p "$1/DEBIAN"
  { echo "Package: $2"; echo "Version: $3"; echo "Architecture: arm64"
    echo "Maintainer: caihong-boot <noreply@localhost>"; [ -n "$4" ] && echo "Depends: $4"
    echo "Section: misc"; echo "Priority: optional"; [ -n "${6:-}" ] && printf '%s\n' "$6"
    echo "Description: $5"; } > "$1/DEBIAN/control"
  dpkg-deb --root-owner-group -Zxz -b "$1" "$OUT/${2}_${3}_arm64.deb" > $W/log.txt || { tail -40 $W/log.txt; exit 1; }
}
deb $P/fastrpc caihong-fastrpc 0~git20260911.d247519-1 "libc6, libyaml-0-2, libbsd0" \
  "Qualcomm FastRPC ADSP libraries (qualcomm/fastrpc)"
deb $P/libssc caihong-libssc 0.4.4-1 "libc6, libglib2.0-0t64, libqmi-glib5, libprotobuf-c1" \
  "Qualcomm Sensor Core library (libssc)"
deb $P/isp iio-sensor-proxy 3.9-0caihong1 \
  "libc6, libglib2.0-0t64, libgudev-1.0-0, libpolkit-gobject-1-0, caihong-libssc (= 0.4.4-1), dbus" \
  "IIO sensors to D-Bus proxy, with Qualcomm SSC support"
mkdir -p $C/DEBIAN
cat > $C/DEBIAN/postinst <<'EOF'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
  if [ ! -e /var/lib/caihong-persist/sensors/registry ] && [ -d /usr/share/caihong/sensors-seed/registry ]; then
    install -d -m 700 /var/lib/caihong-persist/sensors
    cp -a /usr/share/caihong/sensors-seed/registry /var/lib/caihong-persist/sensors/
  fi
  systemctl daemon-reload >/dev/null 2>&1 || true
  systemctl enable caihong-sensors.service >/dev/null 2>&1 || true
  # hexagonrpcd's sensorspd unit attaches to the same PD (skrimix masks it too)
  systemctl mask hexagonrpcd-adsp-sensorspd.service >/dev/null 2>&1 || true
fi
EOF
chmod 755 $C/DEBIAN/postinst
deb $C caihong-sensors 1 "caihong-fastrpc, iio-sensor-proxy (>= 3.9-0caihong1)" \
  "caihong ADSP sensor hub: listener, OEM configuration, registry seed"
ls -l "$OUT"
