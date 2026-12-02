#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build a ready-to-write FAT32 EFI System Partition image (esp.img) offline
# for a fresh OnePlus Pad 2 dual-boot installation.
#
# Populates:
#   \EFI\Linux\<uki>.efi           verified ARM64 Unified Kernel Image
#   \EFI\PAD2\BOOT0.BIN, BOOT1.BIN dual-slot CRC-verified Shelf boot store
#                                  with "Debian" (UKI) and "Android" entries
#
# Never touches a tablet; writes only to --output and prints verified dd
# instructions for the owner to run when ready.
#
# Usage:
#   bash scripts/install/provision-esp.sh \
#     --layout out/gpt/esp-layout.json \
#     --uki out/boot/uki/pad2-debian-*.efi \
#     --output out/boot/esp.img \
#     [--default linux|android] [--label "Debian"] [--timeout 5] [--local]
#
# Or pass ESP geometry directly instead of --layout:
#   --part-number N --part-start LBA --part-size LBAS --part-guid UUID
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
LAYOUT=""
PART_NUM=""
PART_START=""
PART_SIZE=""
PART_GUID=""
SECTOR_SIZE=4096
UKI=""
OUTPUT=""
DEFAULT_OS="linux"
LABEL="Debian"
TIMEOUT=5
USE_LOCAL=0

while [ $# -gt 0 ]; do
  case "$1" in
    --layout) LAYOUT=$2; shift 2 ;;
    --part-number) PART_NUM=$2; shift 2 ;;
    --part-start) PART_START=$2; shift 2 ;;
    --part-size) PART_SIZE=$2; shift 2 ;;
    --part-guid) PART_GUID=$2; shift 2 ;;
    --sector-size) SECTOR_SIZE=$2; shift 2 ;;
    --uki) UKI=$2; shift 2 ;;
    --output) OUTPUT=$2; shift 2 ;;
    --default) DEFAULT_OS=$2; shift 2 ;;
    --label) LABEL=$2; shift 2 ;;
    --timeout) TIMEOUT=$2; shift 2 ;;
    --local) USE_LOCAL=1; shift ;;
    -h|--help)
      sed -n '3,22p' "$0" | sed 's/^# \{0,1\}//'
      exit 0
      ;;
    *) echo "Unknown argument: $1" >&2; exit 1 ;;
  esac
done

[ -n "$UKI" ] && [ -f "$UKI" ] || { echo "Missing --uki FILE" >&2; exit 1; }
[ -n "$OUTPUT" ] || { echo "Missing --output FILE" >&2; exit 1; }
case "$DEFAULT_OS" in
  linux|android) ;;
  *) echo "--default must be 'linux' or 'android'" >&2; exit 1 ;;
esac

if [ -n "$LAYOUT" ]; then
  [ -f "$LAYOUT" ] || { echo "Missing --layout $LAYOUT" >&2; exit 1; }
  read -r PART_NUM PART_START PART_SIZE PART_GUID SECTOR_SIZE <<EOF
$(python3 -I - "$LAYOUT" <<'PYEOF'
import json, sys
d = json.load(open(sys.argv[1]))
e = d.get("esp") or sys.exit("esp-layout.json has no 'esp' entry")
print(e["partition"], e["start"], e["size"], e["guid"], d.get("sector_size", 4096))
PYEOF
)
EOF
fi

[ -n "$PART_NUM" ] && [ -n "$PART_START" ] && [ -n "$PART_SIZE" ] && [ -n "$PART_GUID" ] || {
  echo "Provide --layout esp-layout.json or all of --part-number/--part-start/--part-size/--part-guid" >&2
  exit 1
}

# Verify the UKI structure offline before staging anything.
python3 -I "$ROOT/uefi/boot/verify-uki.py" --image "$UKI" >/dev/null

TMP=$(mktemp -d "${TMPDIR:-/tmp}/pad2-esp.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

UKI_NAME=$(basename "$UKI")
IMG_BYTES=$((PART_SIZE * SECTOR_SIZE))
mkdir -p "$(dirname "$OUTPUT")"

# Build managed-entries.py JSON config and encode BOOT0.BIN / BOOT1.BIN (gen 1)
python3 -I - "$TMP/entries.json" "$DEFAULT_OS" "$TIMEOUT" "$LABEL" \
  "$PART_NUM" "$PART_START" "$PART_SIZE" "$PART_GUID" "$UKI_NAME" <<'PYEOF'
import json, sys
out, default_os, timeout, label, pnum, pstart, psize, pguid, uki = sys.argv[1:]
linux_entry = {
    "number": 1,
    "label": label,
    "kind": "efi",
    "partition": int(pnum),
    "start": int(pstart),
    "size": int(psize),
    "guid": pguid,
    "path": f"\\EFI\\Linux\\{uki}",
}
android_entry = {
    "number": 0,
    "label": "Android",
    "kind": "android",
}
entries = [linux_entry, android_entry] if default_os == "linux" else [android_entry, linux_entry]
with open(out, "w") as f:
    json.dump({"timeout": int(timeout), "entries": entries}, f, indent=2)
PYEOF

python3 -I "$ROOT/uefi/boot/managed-entries.py" \
  --config "$TMP/entries.json" --generation 1 --output "$TMP/BOOT0.BIN"
cp "$TMP/BOOT0.BIN" "$TMP/BOOT1.BIN"

build_fat_image() {
  local img="$1" uki_path="$2" boot0="$3" boot1="$4"
  truncate -s "$IMG_BYTES" "$img"
  mkfs.vfat -F 32 -S "$SECTOR_SIZE" -n PAD2ESP "$img" >/dev/null
  MTOOLS_SKIP_CHECK=1 mmd -i "$img" ::/EFI ::/EFI/Linux ::/EFI/PAD2
  MTOOLS_SKIP_CHECK=1 mcopy -i "$img" "$uki_path" "::/EFI/Linux/$UKI_NAME"
  MTOOLS_SKIP_CHECK=1 mcopy -i "$img" "$boot0" "::/EFI/PAD2/BOOT0.BIN"
  MTOOLS_SKIP_CHECK=1 mcopy -i "$img" "$boot1" "::/EFI/PAD2/BOOT1.BIN"
  fsck.fat -n "$img" >/dev/null
}

if [ "$USE_LOCAL" = 1 ]; then
  for cmd in mkfs.vfat mmd mcopy fsck.fat; do
    command -v "$cmd" >/dev/null 2>&1 || { echo "Missing local tool '$cmd' (install dosfstools + mtools or omit --local)" >&2; exit 1; }
  done
  build_fat_image "$TMP/esp.img" "$UKI" "$TMP/BOOT0.BIN" "$TMP/BOOT1.BIN"
else
  UKI_ABS=$(cd "$(dirname "$UKI")" && pwd)/$(basename "$UKI")
  docker run --rm --platform linux/arm64 \
    -v "$TMP:/work" \
    -v "$UKI_ABS:/uki.efi:ro" \
    -e "IMG_BYTES=$IMG_BYTES" \
    -e "SECTOR_SIZE=$SECTOR_SIZE" \
    -e "UKI_NAME=$UKI_NAME" \
    debian:trixie sh -ec '
      apt-get update -qq && apt-get install -y -qq --no-install-recommends dosfstools mtools >/dev/null 2>&1
      truncate -s "$IMG_BYTES" /work/esp.img
      mkfs.vfat -F 32 -S "$SECTOR_SIZE" -n PAD2ESP /work/esp.img >/dev/null
      MTOOLS_SKIP_CHECK=1 mmd -i /work/esp.img ::/EFI ::/EFI/Linux ::/EFI/PAD2
      MTOOLS_SKIP_CHECK=1 mcopy -i /work/esp.img /uki.efi "::/EFI/Linux/$UKI_NAME"
      MTOOLS_SKIP_CHECK=1 mcopy -i /work/esp.img /work/BOOT0.BIN ::/EFI/PAD2/BOOT0.BIN
      MTOOLS_SKIP_CHECK=1 mcopy -i /work/esp.img /work/BOOT1.BIN ::/EFI/PAD2/BOOT1.BIN
      fsck.fat -n /work/esp.img >/dev/null
    '
fi

mv "$TMP/esp.img" "$OUTPUT"
if command -v sha256sum >/dev/null 2>&1; then
  SUM=$(sha256sum "$OUTPUT" | cut -d' ' -f1)
else
  SUM=$(shasum -a 256 "$OUTPUT" | cut -d' ' -f1)
fi

cat <<EOF
[provision-esp] Built verified FAT32 ESP image:
  file:      $OUTPUT ($IMG_BYTES bytes, $PART_SIZE x ${SECTOR_SIZE}B sectors)
  sha256:    $SUM
  UKI:       \\EFI\\Linux\\$UKI_NAME
  entries:   default=$DEFAULT_OS (Debian #1, Android #0), timeout=${TIMEOUT}s

# PRINTED ONLY — write to the tablet's new 'esp' partition from a Linux shell:
#   DEV=/dev/disk/by-partlabel/esp
#   [ "\$(blockdev --getsize64 "\$DEV")" = "$IMG_BYTES" ] || exit 1
#   blockdev --setrw "\$DEV"
#   dd if=esp.img of="\$DEV" bs=4M conv=fsync oflag=direct status=progress
#   sha256sum "\$DEV"          # must match $SUM
#   fsck.fat -n "\$DEV"
#   blockdev --setro "\$DEV"
EOF
