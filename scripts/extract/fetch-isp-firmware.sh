#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Stages the camera hardware-ISP firmware for RAM-boot tests (linux/patches-isp/,
# docs/research/2026-10-26-camera-hw-isp-stage1.md) in build/isp-firmware/ (gitignored):
#   qcom/sm8650/CAMERA_ICP.mbn   from the device backup (stock /vendor/firmware)
#   qcom/sm8650/bps-striping-bggr10-nv12-{640x480,3264x2448,4208x3120}.bin
#                                Osilvfe's offline BPS striping tables (generated with
#                                Qualcomm's striping library; not on the device, vendor
#                                terms), pinned to caihong-linux-rootfs @ 7e26d6b5cf72
# Every file is checked against the sha256 below (= Osilvfe's firmware/SHA256SUMS).
# Copy the tree to the tablet's /usr/lib/firmware/ (rootfs only, not the initramfs).
#
#   tools/fetch-isp-firmware.sh [BACKUP_FIRMWARE_DIR]
set -euo pipefail
cd "$(dirname "$0")/.."
FW=${1:-"/Volumes/Conasg/Firmware/OnePlus Pad 2/device-backup-2026-10-22/inventory/firmware"}
REPO=Osilvfe/caihong-linux-rootfs
REV=7e26d6b5cf72d8459e3c3d5ee37fd19a968cedee
OUT=build/isp-firmware
D=$OUT/qcom/sm8650
mkdir -p "$D"
cp "$FW/vendor_firmware/CAMERA_ICP.mbn" "$D/"
for r in 640x480 3264x2448 4208x3120; do
  f=bps-striping-bggr10-nv12-$r.bin
  [ -s "$D/$f" ] || gh api -H "Accept: application/vnd.github.raw" \
    "repos/$REPO/contents/firmware/qcom/sm8650/$f?ref=$REV" > "$D/$f"
done
gh api -H "Accept: application/vnd.github.raw" "repos/$REPO/contents/firmware/SOURCE.md?ref=$REV" \
  > "$OUT/SOURCE-osilvfe.md"
(cd "$OUT" && shasum -a 256 -c --quiet) <<'SUMS'
017b854fb15f6f0889718065291f89d0e9624008906d17eed966ce6cd2d620ee  qcom/sm8650/CAMERA_ICP.mbn
ba1ac810e7da1c9b0f5a3699e685092ab814d8a1b96539adbea7c2c679144e5e  qcom/sm8650/bps-striping-bggr10-nv12-640x480.bin
bbb53931e0aa59260c0d088fe987be6260bfe214188f64ed8cd34c21fcce555a  qcom/sm8650/bps-striping-bggr10-nv12-3264x2448.bin
1a4181312c0c202901d1497fcb0189ea0ca2305236fd9ee0f4ec705902ee47c4  qcom/sm8650/bps-striping-bggr10-nv12-4208x3120.bin
SUMS
chmod -R u+w,go+rX "$OUT"
ls -l "$D"
