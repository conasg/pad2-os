#!/bin/sh
# Separate package: preserve the installed Power helper and sleep-image hashes.
set -eu
binary=${1:?usage: package-ambient.sh VERIFIED_BINARY GNOME_SOURCE OUTPUT_DIRECTORY}
source=${2:?usage: package-ambient.sh VERIFIED_BINARY GNOME_SOURCE OUTPUT_DIRECTORY}
out=${3:?usage: package-ambient.sh VERIFIED_BINARY GNOME_SOURCE OUTPUT_DIRECTORY}
mkdir -p "$out"
stage=$(mktemp -d "$out/ambient-package.XXXXXX")
chmod 0755 "$stage"
trap 'rm -rf "$stage"' EXIT HUP INT TERM
install -d "$stage/DEBIAN" "$stage/usr/libexec" \
    "$stage/usr/lib/systemd/user/org.gnome.SettingsDaemon.Power.service.d" \
    "$stage/usr/share/doc/caihong-ambient-smoothing"
install -m755 "$binary" "$stage/usr/libexec/caihong-gsd-power-smooth"
cat > "$stage/DEBIAN/control" <<'CONTROL'
Package: caihong-ambient-smoothing
Version: 0.1~20261103.1
Architecture: arm64
Maintainer: Caihong local development
Depends: gnome-settings-daemon (= 48.1-1), caihong-gnome-power (= 0.1~20261103.3)
Section: gnome
Priority: optional
Description: Smooth automatic brightness at native backlight resolution
 Adds a short continuous ambient-only output ramp to the existing patched
 GNOME48.1 power service. Manual brightness remains immediate; blanking and
 suspend cancel the ramp. No kernel, Power-helper or sleep policy is changed.
CONTROL
cat > "$stage/usr/lib/systemd/user/org.gnome.SettingsDaemon.Power.service.d/50-caihong-ambient-smoothing.conf" <<'UNIT'
[Service]
ExecStart=
ExecStart=/usr/libexec/caihong-gsd-power-smooth
UNIT
install -m644 "$source/COPYING" "$stage/usr/share/doc/caihong-ambient-smoothing/COPYING"
install -m644 /patches/ambient-brightness-transitions.patch \
    "$stage/usr/share/doc/caihong-ambient-smoothing/ambient-brightness-transitions.patch"
cat > "$stage/usr/share/doc/caihong-ambient-smoothing/README" <<'DOC'
Debian GNOME48.1-1 plus the existing caihong-gnome-power0.1~20261103.3
explicit-blank fix and the included ambient transition patch.

Automatic brightness uses fractional percentages and native backlight levels.
An80ms output time constant smooths steps; repeated sensor readings retarget the
same ramp without resetting it. The existing sensor filter remains unchanged.
Manual changes, disabling automatic brightness, idle dimming, blanking and
session shutdown cancel the ramp. No timer remains when the target is reached.

Installation does not restart the session. Reload the user manager and arrange
a controlled power-service restart, or use the next normal session startup.
Rollback: remove caihong-ambient-smoothing and reload/restart the power service.
The earlier patched GNOME binary and its Power-helper files are left intact.
The exact dependencies require review before upgrading those base packages.
DOC
dpkg-deb --root-owner-group --build "$stage" "$out/caihong-ambient-smoothing_0.1~20261103.1_arm64.deb"
