#!/bin/sh
# Package the narrow GNOME48.1 explicit-blank fix separately from Debian's files.
set -eu
src=${1:?usage: package.sh GNOME_SOURCE_ROOT OUTPUT_DIRECTORY}
out=${2:?usage: package.sh GNOME_SOURCE_ROOT OUTPUT_DIRECTORY}
mkdir -p "$out"
stage=$(mktemp -d "$out/package.XXXXXX")
chmod 0755 "$stage"
installed=$(mktemp -d "$out/installed.XXXXXX")
trap 'rm -rf "$stage" "$installed"' EXIT HUP INT TERM
# Meson rewrites the build-only libgsd.so runpath during installation.
meson install -C "$src/_build" --no-rebuild --destdir "$installed"
install -d "$stage/DEBIAN" "$stage/usr/libexec" \
 "$stage/usr/lib/systemd/user/org.gnome.SettingsDaemon.Power.service.d" \
 "$stage/usr/lib/systemd/system/caihong-powerkey.service.d" \
 "$stage/usr/share/doc/caihong-gnome-power"
install -m755 "$installed/usr/libexec/gsd-power" "$stage/usr/libexec/caihong-gsd-power"
strip --strip-unneeded "$stage/usr/libexec/caihong-gsd-power"
cc -D_GNU_SOURCE -O2 -Wall -Wextra -Werror /powerkey/caihong-powerkey.c -o "$stage/usr/libexec/caihong-powerkey"
install -m755 /patches/caihong-screen-off.py "$stage/usr/libexec/caihong-screen-off.py"
cat > "$stage/usr/lib/systemd/system/caihong-powerkey.service.d/40-caihong-packaged-helper.conf" <<'UNIT'
[Service]
ExecStart=
ExecStart=/usr/libexec/caihong-powerkey
UNIT
cat > "$stage/DEBIAN/control" <<'CONTROL'
Package: caihong-gnome-power
Version: 0.1~20261103.3
Architecture: arm64
Maintainer: Caihong local development
Depends: gnome-settings-daemon (= 48.1-1)
Section: gnome
Priority: optional
Description: Preserve explicit screen blanking after a recent GNOME wake
 Exact Debian GNOME power48.1 service with a narrow temporary-wake timer fix.
 Uses the normal GNOME service and authentication interfaces. No system-sleep,
 kernel, charger or firmware setting is changed by this package.
CONTROL
cat > "$stage/usr/lib/systemd/user/org.gnome.SettingsDaemon.Power.service.d/40-caihong-explicit-blank.conf" <<'UNIT'
[Service]
# Same GNOME power service, with explicit blank cancelling an older wake timer.
ExecStart=
ExecStart=/usr/libexec/caihong-gsd-power
UNIT
install -m644 "$src/COPYING" "$stage/usr/share/doc/caihong-gnome-power/COPYING"
cp /patches/explicit-blank-cancels-temporary-wake.patch /patches/explicit-blank-regression.patch "$stage/usr/share/doc/caihong-gnome-power/"
cat > "$stage/usr/share/doc/caihong-gnome-power/README" <<'DOC'
Source: Debian gnome-settings-daemon48.1-1 plus the included patch.
The original Debian /usr/libexec/gsd-power and local Power helper are left intact. The user-service
ExecStart override applies on the next service/session restart.
A running session needs a user-manager daemon-reload and controlled service
restart. No automatic session restart is performed by package installation.

Rollback: remove caihong-gnome-power, reload the user manager and restart its
power service (or log out/in). The original Debian executable is then selected.
The exact-version dependency deliberately requires reviewing this patch before
upgrading the base GNOME daemon. No kernel/boot/charger change is included.
DOC
dpkg-deb --root-owner-group --build "$stage" "$out/caihong-gnome-power_0.1~20261103.3_arm64.deb"
