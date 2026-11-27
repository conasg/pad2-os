#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the UEFI menu's Linux boot files for ESP EFI/PAD2/LINUX/:
#   Image.efi, pad2.dtb, initrd.gz, cmdline.utf16, and LINUX.BIN manifest.
#
# Usage:
#   KDIR=out/kernel bash uefi/menu/build-linux-files.sh [OUTDIR]
#
# Environment:
#   KDIR     kernel build directory (default: out/kernel)
#   FW       firmware tree (default: blobs/firmware)
#   BT_ADDR  per-unit Bluetooth address file (default: blobs/unit/bt_bdaddr)
#
# Offline only; never contacts a tablet.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:-$ROOT/out/boot/linux}
KDIR=${KDIR:-$ROOT/out/kernel}
FW=${FW:-$ROOT/blobs/firmware}
BT_ADDR=${BT_ADDR:-$ROOT/blobs/unit/bt_bdaddr}

[ ! -e "$OUT" ] || { echo "refusing existing $OUT" >&2; exit 1; }
[ -f "$KDIR/Image" ] || { echo "missing $KDIR/Image (run scripts/build/build-kernel.sh first)" >&2; exit 1; }
[ -d "$FW/qcom/sm8650" ] || { echo "missing firmware at $FW/qcom/sm8650" >&2; exit 1; }

mkdir -p "$OUT/files"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

# Kernel (arm64 Image is its own EFI stub)
cp "$KDIR/Image" "$OUT/files/Image.efi"
[ "$(head -c 2 "$OUT/files/Image.efi")" = MZ ] && [ "$(dd if="$OUT/files/Image.efi" bs=1 skip=56 count=4 status=none)" = "$(printf 'ARM\x64')" ] \
  || { echo "$KDIR/Image is not an arm64 EFI-stub Image" >&2; exit 1; }

# Device tree (strip stale /hypervisor, inject per-unit BT address, pad for EFI stub)
bash "$ROOT/scripts/build/make-debug-dtb.sh" "$KDIR/sm8650-oneplus-caihong.dtb" "$T/debug.dtb"
BT=/soc@0/geniqup@8c0000/serial@898000/bluetooth
if [ -f "$BT_ADDR" ]; then
  # hci_qca expects local-bd-address bytes reversed
  # shellcheck disable=SC2046
  fdtput -t bx "$T/debug.dtb" "$BT" local-bd-address $(tr ':' '\n' < "$BT_ADDR" | sed -n '1!G;h;$p')
else
  echo "warning: no Bluetooth address ($BT_ADDR); Bluetooth controller keeps placeholder address" >&2
fi
dtc -q -I dtb -O dtb -p 262144 -o "$OUT/files/pad2.dtb" "$T/debug.dtb"

# Initramfs (full kernel modules + boot-time ADSP/CDSP/GPU/touch/audio firmware)
if [ -d "$KDIR/modroot/lib/modules" ]; then
  MODROOT=$KDIR/modroot
elif [ -d "$KDIR/modules/lib/modules" ]; then
  MODROOT=$KDIR/modules
else
  echo "missing module tree under $KDIR/{modroot,modules}/lib/modules" >&2
  exit 1
fi
KV=$(ls "$MODROOT/lib/modules")
[ "$(echo "$KV" | wc -l)" -eq 1 ] || { echo "expected one module tree in $MODROOT" >&2; exit 1; }
docker run --rm --platform linux/arm64 \
  -v "$ROOT:/src:ro" \
  -v "$(cd "$MODROOT" && pwd):/modroot:ro" \
  -v "$(cd "$FW" && pwd):/fw:ro" \
  -v "$T:/o" \
  -e "MODTREE=/modroot/lib/modules/$KV" \
  -e "INIT=/src/uefi/menu/init" \
  caihong-kernel-builder bash /src/scripts/build/build-initramfs.sh /o /src /fw initrd | tail -1
mv "$T/initrd.cpio.gz" "$OUT/files/initrd.gz"

# Command line: UTF-16LE with NUL terminator
tr -d '\n' < "$ROOT/uefi/menu/linux-cmdline.txt" \
  | python3 -I -c 'import sys; sys.stdout.buffer.write((sys.stdin.read()+"\0").encode("utf-16-le"))' \
  > "$OUT/files/cmdline.utf16"

python3 -I "$ROOT/uefi/menu/storage/prepare-linux-manifest.py" --files "$OUT/files" --output-dir "$OUT/manifest"
cp "$OUT/manifest/LINUX.BIN" "$OUT/files/LINUX.BIN"
(cd "$OUT/files" && shasum -a 256 Image.efi pad2.dtb initrd.gz cmdline.utf16 LINUX.BIN)
