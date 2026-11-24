#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the OnePlus Pad 2 kernel, DTB, and in-tree modules from pad2-linux.
#
# Run natively on ARM64 Linux (e.g. OrbStack Ubuntu):
#   KERNEL_DIR=/home/conasg/pad2-linux bash scripts/build/build-kernel.sh [OUTDIR]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
# shellcheck source=../../kernel.lock
source "$ROOT/kernel.lock"

KERNEL_DIR=${KERNEL_DIR:-$KERNEL_REPO}
OUT=${1:-$ROOT/out/kernel}
BUILD_DIR=${BUILD_DIR:-/tmp/pad2-kernel-obj}
JOBS=${JOBS:-$(nproc)}
LOCALVERSION=${LOCALVERSION:-$KERNEL_LOCALVERSION}
DEFCONFIG=${DEFCONFIG:-$KERNEL_DEFCONFIG}

if [ ! -d "$KERNEL_DIR/.git" ]; then
  echo "Kernel repository not found at $KERNEL_DIR (set KERNEL_DIR=/path/to/pad2-linux)" >&2
  exit 1
fi

ACTUAL_COMMIT=$(git -C "$KERNEL_DIR" rev-parse HEAD)
if [ "${ALLOW_UNPINNED_KERNEL:-0}" != 1 ] && [ "$ACTUAL_COMMIT" != "$KERNEL_COMMIT" ]; then
  echo "Kernel HEAD ($ACTUAL_COMMIT) differs from kernel.lock ($KERNEL_COMMIT)." >&2
  echo "Set ALLOW_UNPINNED_KERNEL=1 to build anyway, or update kernel.lock." >&2
  exit 1
fi

mkdir -p "$OUT" "$BUILD_DIR"
kmake=(make -C "$KERNEL_DIR" O="$BUILD_DIR" ARCH=arm64 LLVM=1 "LOCALVERSION=$LOCALVERSION")

"${kmake[@]}" "$DEFCONFIG"
"${kmake[@]}" -j"$JOBS" Image qcom/sm8650-oneplus-caihong.dtb modules

RELEASE=$("${kmake[@]}" -s kernelrelease)
rm -rf "$OUT/modroot"
"${kmake[@]}" INSTALL_MOD_PATH="$OUT/modroot" INSTALL_MOD_STRIP=1 modules_install
depmod -b "$OUT/modroot" "$RELEASE"
rm -f "$OUT/modroot/lib/modules/$RELEASE/build" "$OUT/modroot/lib/modules/$RELEASE/source"

cp "$BUILD_DIR/arch/arm64/boot/Image" "$OUT/Image"
cp "$BUILD_DIR/arch/arm64/boot/dts/qcom/sm8650-oneplus-caihong.dtb" "$OUT/sm8650-oneplus-caihong.dtb"
cp "$BUILD_DIR/.config" "$OUT/config"
cp "$BUILD_DIR/Module.symvers" "$BUILD_DIR/System.map" "$OUT/"
printf '%s\n' "$RELEASE" > "$OUT/kernelrelease"
printf '%s\n' "$ACTUAL_COMMIT" > "$OUT/kernel-commit"

(cd "$OUT" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)
echo "Built $RELEASE ($ACTUAL_COMMIT) into $OUT"
