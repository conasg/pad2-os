#!/usr/bin/env bash
# Builds everything this unit boots through, from source plus the destination tablet's
# backup: the UEFI menu image for boot_b and the Linux files the menu loads from the ESP.
#
#   STOCK=... FW=... bash repro/build-boot.sh [OUTDIR]
#
#   STOCK  the destination tablet's stock 1301 boot image (backup partitions/boot_b.img)
#   FW     the backup's inventory/firmware
#   KDIR   kernel build (default build/repro/kernel, from repro/build-kernel.sh)
#   MU_VOLUME  Mu source-tree volume; created by uefi/menu/make-mu-tree.sh if missing
#
# Outputs in OUTDIR (default build/repro/boot):
#   menu/candidate/pad2-v48-native-kpoc-gzip-avb.img   boot_b (RAM-test with fastboot boot)
#   linux/files/{Image.efi,pad2.dtb,initrd.gz,cmdline.utf16,LINUX.BIN}   ESP EFI/PAD2/LINUX
# Nothing here contacts a tablet. Installing either output is a separate, owner-approved
# step (docs/SAFETY.md).
set -euo pipefail
cd "$(dirname "$0")/.."
: "${STOCK:?Set STOCK to the destination tablet's stock boot image}"
: "${FW:?Set FW to the destination backup's inventory/firmware directory}"
OUT=${1:-build/repro/boot}
KDIR=${KDIR:-build/repro/kernel}
MU_VOLUME=${MU_VOLUME:-pad2-mu-tree-repro}
[ ! -e "$OUT" ] || { echo "refusing existing $OUT" >&2; exit 1; }
mkdir -p "$OUT"

docker volume inspect "$MU_VOLUME" >/dev/null 2>&1 || bash uefi/menu/make-mu-tree.sh "$MU_VOLUME"

# The installed menu: v48 (ABL boot-mode policy, native Shut down) on the integrated UFS driver.
python3 uefi/menu/storage/build-storage-probe.py --stock "$STOCK" --mu-volume "$MU_VOLUME" \
  --source-manifest uefi/menu/mu-sources.json --output-dir "$OUT/menu" \
  --standard --stock-ufs --stock-ufs-binary integrated --linux-file-boot --external-linux \
  --managed-entries --boot-disk-only --power-actions --boot-mode-policy

KDIR="$KDIR" FW="$FW" bash uefi/menu/build-linux-files.sh "$OUT/linux"
shasum -a 256 "$OUT/menu/candidate/"*.img
