#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Speaker firmware for caihong (linux/audio/README.md); called by collect-firmware.sh,
# can run on its own. Needs Docker (debian:trixie for alsatplg and debugfs).
#
#   tools/collect-audio-firmware.sh [BACKUP_DIR]
#
# BACKUP_DIR: the device backup (holds inventory/ and partitions/). Output:
#   build/rootfs-fw/qcom/sm8650/oneplus/caihong/aw882xx_acf.bin   stock AW88261 profiles
#   build/rootfs-fw/qcom/caihong/OnePlus-Pad-2-tplg.bin           built from linux/audio/topology
#   build/firmware-initramfs/...                                  the same two (built-in drivers
#                                                                 load them before the root is up)
#   build/unit/aw_cali.bin       this unit's speaker calibration (not in git; build-rootfs.sh
#                                installs it to /lib/firmware/qcom/caihong/)
# persist.img is only read, from a temporary copy, never mounted.
set -euo pipefail
cd "$(dirname "$0")/.."
B=${1:-"/Volumes/Conasg/Firmware/OnePlus Pad 2/device-backup-2026-10-22"}
OUT=build/rootfs-fw INI=build/firmware-initramfs UNIT=build/unit
A=qcom/sm8650/oneplus/caihong T=qcom/caihong
mkdir -p "$OUT/$A" "$OUT/$T" "$INI/$A" "$INI/$T" "$UNIT"

cp "$B/inventory/firmware/odm_firmware/aw882xx_acf.bin" "$OUT/$A/"
cp "$OUT/$A/aw882xx_acf.bin" "$INI/$A/"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/caihong-audio.XXXXXX")
trap 'rm -rf "$TMP"' EXIT
cp "$B/partitions/persist.img" "$TMP/persist.img"
chmod 444 "$TMP/persist.img"
mkdir "$TMP/out"
docker run --rm --platform linux/arm64 -v "$PWD/linux/audio/topology:/src:ro" \
  -v "$TMP/persist.img:/persist.img:ro" -v "$TMP/out:/out" debian:trixie sh -ec '
  apt-get update -qq && apt-get install -y -qq --no-install-recommends alsa-utils e2fsprogs >/dev/null 2>&1
  cd /src && ALSA_CONFIG_TPLG=/src alsatplg -c topology.conf -o /out/OnePlus-Pad-2-tplg.bin
  debugfs -R "dump /media/aw_cali.bin /out/aw_cali.bin" /persist.img 2>/dev/null'
cp "$TMP/out/OnePlus-Pad-2-tplg.bin" "$OUT/$T/"
cp "$TMP/out/OnePlus-Pad-2-tplg.bin" "$INI/$T/"

# the driver's own check (sound/soc/qcom/caihong.c): 40 bytes, four right-aligned
# decimal milliohm records, each 4000..30000
python3 -I - "$TMP/out/aw_cali.bin" <<'PYEOF'
import sys
d = open(sys.argv[1], "rb").read()
assert len(d) == 40, f"aw_cali.bin is {len(d)} bytes, expected 40"
re = [int(d[i:i + 10].decode("ascii").strip()) for i in range(0, 40, 10)]
assert all(4000 <= r <= 30000 for r in re), f"RE out of range: {re}"
print("aw_cali.bin RE (mOhm, amps 0-3):", *re)
PYEOF
install -m 600 "$TMP/out/aw_cali.bin" "$UNIT/aw_cali.bin"
ls -l "$OUT/$A" "$OUT/$T" "$UNIT/aw_cali.bin"
