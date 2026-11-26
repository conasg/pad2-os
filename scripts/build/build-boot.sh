#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the UEFI d20 boot image (for boot_b) and the ESP Linux boot files.
#
# Usage:
#   PAD2_STOCK_BOOT=/path/to/stock-boot.img KDIR=out/kernel bash scripts/build/build-boot.sh [OUTDIR]
#
# Offline only; never contacts a tablet (see docs/SAFETY.md).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:-$ROOT/out/boot}
KDIR=${KDIR:-$ROOT/out/kernel}
FW=${FW:-$ROOT/blobs/firmware}

[ ! -e "$OUT" ] || { echo "refusing existing $OUT" >&2; exit 1; }
mkdir -p "$OUT"

bash "$ROOT/scripts/build/build-uefi.sh" --output-dir "$OUT/uefi"
KDIR="$KDIR" FW="$FW" bash "$ROOT/uefi/menu/build-linux-files.sh" "$OUT/linux"
shasum -a 256 "$OUT/uefi/candidate/"*.img
