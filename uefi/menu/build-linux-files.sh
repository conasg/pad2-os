#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Builds the UEFI menu's Linux boot files, as published to the ESP's EFI/PAD2/LINUX/:
# Image.efi, pad2.dtb, initrd.gz, cmdline.utf16 and their LINUX.BIN manifest
# (uefi/menu/storage/Pad2ExternalLinuxFiles.h loads and checks them).
#
#   uefi/menu/build-linux-files.sh OUTDIR
#
#   KDIR  kernel build (Image, sm8650-oneplus-caihong.dtb, modroot/lib/modules/<release>)
#   FW    the backup's inventory/firmware (ADSP/CDSP/GPU files for the initramfs)
#   EXTRA_FW  further initramfs firmware (default build/firmware-initramfs)
#   BT_ADDR   this unit's Bluetooth address file (default build/unit/bt_bdaddr, not in git)
#   SLEEP_PAYLOAD  a directory holding sleep-candidate/ (repro/prepare-sleep.py --payload-dir),
#             for daily system sleep; without it the installed Debian keeps sleep blocked
#             A native VRR payload also selects the matching MSM boot options.
#
# Offline only; publishing to the ESP is a separate, guarded step (docs/SAFETY.md).
# The kernel is copied as is (an arm64 Image is its own EFI stub); the DTB is
# linux/make-debug-dtb.sh's, with the unit's Bluetooth address, padded so the EFI stub
# can add /chosen; the initramfs is linux/build-initramfs.sh's with the kernel's full
# module tree and uefi/menu/init; the command line is uefi/menu/linux-cmdline.txt with
# repro/kernel/camera-cmdline.txt in place of CAMERA.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=${1:?usage: build-linux-files.sh OUTDIR}
KDIR=${KDIR:-build/linux-7.3}
: "${FW:?Set FW to the backup inventory/firmware directory}"
EXTRA_FW=${EXTRA_FW:-build/firmware-initramfs}
BT_ADDR=${BT_ADDR:-build/unit/bt_bdaddr}
[ ! -e "$OUT" ] || { echo "refusing existing $OUT" >&2; exit 1; }
vrr_options=
if [ -n "${SLEEP_PAYLOAD:-}" ]; then
  vrr_options=$(python3 -I - "$SLEEP_PAYLOAD/sleep-candidate/manifest.json" "$KDIR/kernel-notes.txt" <<'PY'
import json
from pathlib import Path
import re
import sys

manifest = json.loads(Path(sys.argv[1]).read_text())
policy = manifest.get('desktopPolicy')
if policy is None:
    sys.exit(0)
if policy != 'native-vrr':
    sys.exit('Unknown sleep desktop policy')
floor = manifest['vrrFloorHz']
if type(floor) is not int or floor not in (30, 48, 50, 60, 90, 120):
    sys.exit('Unsupported Pad 2 VRR floor')
build = re.search(r'Build ID: ([0-9a-f]+)', Path(sys.argv[2]).read_text())
if build is None or build.group(1) != manifest['kernelBuildID']:
    sys.exit('Native VRR sleep payload does not match the kernel build')
print(f' msm.dpu_seamless_vfp=0 msm.caihong_qsync_floor={floor}'
      ' msm.caihong_native_vrr=1 msm.caihong_reuse_dsc=1')
PY
)
fi
mkdir -p "$OUT/files"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT

# kernel
cp "$KDIR/Image" "$OUT/files/Image.efi"
[ "$(head -c 2 "$OUT/files/Image.efi")" = MZ ] && [ "$(dd if="$OUT/files/Image.efi" bs=1 skip=56 count=4 status=none)" = "$(printf 'ARM\x64')" ] \
  || { echo "$KDIR/Image is not an arm64 EFI-stub Image" >&2; exit 1; }

# device tree
bash linux/make-debug-dtb.sh "$KDIR/sm8650-oneplus-caihong.dtb" "$T/debug.dtb"
BT=/soc@0/geniqup@8c0000/serial@898000/bluetooth
if [ -f "$BT_ADDR" ]; then
  # hci_qca wants local-bd-address bytes reversed
  # shellcheck disable=SC2046
  fdtput -t bx "$T/debug.dtb" $BT local-bd-address $(tr ':' '\n' < "$BT_ADDR" | sed -n '1!G;h;$p')
else
  echo "warning: no Bluetooth address ($BT_ADDR); the controller stays unconfigured" >&2
fi
dtc -q -I dtb -O dtb -p 262144 -o "$OUT/files/pad2.dtb" "$T/debug.dtb"

# initramfs
KV=$(ls "$KDIR/modroot/lib/modules")
[ "$(echo "$KV" | wc -l)" -eq 1 ] || { echo "expected one module tree in $KDIR/modroot" >&2; exit 1; }
docker run --rm --platform linux/arm64 -v "$PWD:/src:ro" -v "$(cd "$KDIR/modroot" && pwd):/modroot:ro" \
  -v "$(cd "$FW" && pwd):/fw:ro" -v "$(cd "$EXTRA_FW" && pwd):/xfw:ro" -v "$T:/o" \
  ${SLEEP_PAYLOAD:+-v "$(cd "$SLEEP_PAYLOAD" && pwd):/sleep:ro" -e EXTRA_ROOT=/sleep} \
  -e MODTREE="/modroot/lib/modules/$KV" -e EXTRA_FW=/xfw -e INIT=/src/uefi/menu/init \
  caihong-kernel-builder bash /src/linux/build-initramfs.sh /o /src /fw initrd | tail -1
mv "$T/initrd.cpio.gz" "$OUT/files/initrd.gz"

# command line: UTF-16LE with its terminator
{
  sed "s/CAMERA/$(tr -d '\n' < repro/kernel/camera-cmdline.txt)/" uefi/menu/linux-cmdline.txt | tr -d '\n'
  printf '%s' "$vrr_options"
} \
  | python3 -I -c 'import sys; sys.stdout.buffer.write((sys.stdin.read()+"\0").encode("utf-16-le"))' \
  > "$OUT/files/cmdline.utf16"

python3 -I uefi/menu/storage/prepare-linux-manifest.py --files "$OUT/files" --output-dir "$OUT/manifest"
cp "$OUT/manifest/LINUX.BIN" "$OUT/files/LINUX.BIN"
(cd "$OUT/files" && shasum -a 256 Image.efi pad2.dtb initrd.gz cmdline.utf16 LINUX.BIN)
