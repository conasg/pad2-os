#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DRAFT (docs/research/2026-10-26-sensors.md), meant for tools/collect-sensor-files.sh.
# Sensor files for caihong from the owner's own stock files. Needs Docker.
#
#   collect-sensor-files.sh [BACKUP_DIR] [OTA_ZIP]
#
# Output:
#   build/sensors-data/vendor/etc/sensors/{sns_reg_config,config/*}   stock 1301 vendor
#   build/sensors-data/vendor/etc/sensors/socinfo/*                    4 board fields
#   build/sensors-data/vendor/dsp/adsp/sns_tppe.so                     stock dsp partition
#   build/sensors-data/odm/etc/sensor/config/*                         stock 1301 odm
#   build/unit/sensors/registry/...   this unit's SSC registry from persist.img (not in git)
#
# persist.img is only read, from a temporary read-only copy, never mounted (debugfs rdump),
# as in tools/collect-audio-firmware.sh. The OTA images are only read.
# The result is checked against the SHA-256 list RubyLegend/skrimix publish with their
# caihong-sensors.tar.gz (linux/pmos/firmware-oneplus-pineapple/caihong-sensors.txt):
# on 2026-10-26 every config file of the 1301 OTA matched it.
set -euo pipefail
cd "$(dirname "$0")/.."
B=${1:-"/Volumes/Conasg/Firmware/OnePlus Pad 2/device-backup-2026-10-22"}
OTA=${2:-"/Volumes/Conasg/Firmware/OnePlus Pad 2/OPD2403EEA_16.0.5.1301(EX01)_REVERT.zip"}
OUT=build/sensors-data UNIT=build/unit/sensors
rm -rf "$OUT" "$UNIT"
mkdir -p "$OUT" "$UNIT"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/caihong-sensors.XXXXXX")
trap 'rm -rf "$TMP"' EXIT
python3 -I tools/ota_extract.py "$OTA" "$TMP" odm,vendor >/dev/null
cp "$B/partitions/persist.img" "$TMP/persist.img"
chmod 444 "$TMP/persist.img" "$TMP"/odm.img "$TMP"/vendor.img
mkdir "$TMP/out"
docker run --rm --platform linux/arm64 -v "$TMP:/in:ro" -v "$TMP/out:/out" debian:trixie sh -ec '
  apt-get update -qq && apt-get install -y -qq --no-install-recommends erofs-utils e2fsprogs >/dev/null 2>&1
  mkdir -p /out/odm /out/vendor /out/persist
  # whole-image extraction, then keep only the sensor trees (fsck.erofs can fail on
  # unrelated odm entries; the sensor files come out complete, checked below)
  fsck.erofs --extract=/out/odm-all /in/odm.img >/dev/null 2>&1 || true
  fsck.erofs --extract=/out/vendor-all /in/vendor.img >/dev/null 2>&1 || true
  mkdir -p /out/odm/etc/sensor /out/vendor/etc
  cp -a /out/odm-all/etc/sensor/config /out/odm/etc/sensor/
  cp -a /out/vendor-all/etc/sensors /out/vendor/etc/
  rm -rf /out/odm-all /out/vendor-all
  debugfs -R "rdump /sensors /out/persist" /in/persist.img >/dev/null 2>&1'

mkdir -p "$OUT/odm/etc/sensor" "$OUT/vendor/etc/sensors" "$OUT/vendor/dsp/adsp"
cp -a "$TMP/out/odm/etc/sensor/config" "$OUT/odm/etc/sensor/"
cp -a "$TMP/out/vendor/etc/sensors/config" "$TMP/out/vendor/etc/sensors/sns_reg_config" "$OUT/vendor/etc/sensors/"
# /vendor/dsp is the dsp partition; the backup inventory holds its files
cp "$B/inventory/firmware/vendor_dsp/adsp/sns_tppe.so" "$OUT/vendor/dsp/adsp/"

# Mainline socinfo has soc_id (577) and revision (2.0) in stock's format, but not these
# four. Values from this unit's stock /sys/devices/soc0 (inventory/system/soc0.txt).
mkdir -p "$OUT/vendor/etc/sensors/socinfo"
for f in hw_platform platform_subtype platform_subtype_id platform_version; do
  v=$(sed -n "s/^$f: //p" "$B/inventory/system/soc0.txt")
  [ -n "$v" ] || { echo "no $f in soc0.txt" >&2; exit 1; }
  printf '%s\n' "$v" > "$OUT/vendor/etc/sensors/socinfo/$f"
  sed -i '' -e "s|/sys/devices/soc0/$f\$|/vendor/etc/sensors/socinfo/$f|" "$OUT/vendor/etc/sensors/sns_reg_config"
done

# per-unit registry (factory calibration, gyro calibration tables, parsed configs)
cp -a "$TMP/out/persist/sensors/registry" "$UNIT/registry"
for f in sns_reg_version parsed_file_list.csv; do
  [ -s "$UNIT/registry/$f" ] || { echo "persist registry lacks $f" >&2; exit 1; }
done

# cross-check against the published list (skips the adapted sns_reg_config and the
# socinfo files, whose content differs by design)
LIST=linux/pmos/firmware-oneplus-pineapple/caihong-sensors.txt
grep -E '^[0-9a-f]{64}  (vendor|odm)/' "$LIST" | grep -v -e sns_reg_config -e /socinfo/ |
  (cd "$OUT" && shasum -a 256 -c --quiet -) && echo "sensor files match $LIST"
find "$OUT" -type f | wc -l | xargs echo "files:"
find "$UNIT" -type f | wc -l | xargs echo "registry entries:"
