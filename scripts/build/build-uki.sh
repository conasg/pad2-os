#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build a verified ARM64 Unified Kernel Image (UKI) for OnePlus Pad 2 (caihong).
#
# Usage:
#   KDIR=out/kernel bash scripts/build/build-uki.sh [OUTDIR]
#   LINUX_FILES=out/boot/linux/files bash scripts/build/build-uki.sh [OUTDIR]
#
# Environment:
#   KDIR         kernel build directory (default: out/kernel)
#   LINUX_FILES  reuse an already-built EFI/PAD2/LINUX directory (optional)
#   FW           firmware tree (default: blobs/firmware)
#   BT_ADDR      per-unit Bluetooth address file (default: blobs/unit/bt_bdaddr)
#   STUB         ARM64 systemd-stub binary (default: /usr/lib/systemd/boot/efi/linuxaa64.efi.stub)
#   UKIFY        ukify executable (default: /usr/bin/ukify or /usr/lib/systemd/ukify)
#   INSTALLATION installation prefix for filename (default: pad2-debian)
#
# Offline only; never contacts a tablet (see docs/SAFETY.md).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:-$ROOT/out/boot/uki}
KDIR=${KDIR:-$ROOT/out/kernel}
FW=${FW:-$ROOT/blobs/firmware}
BT_ADDR=${BT_ADDR:-$ROOT/blobs/unit/bt_bdaddr}
STUB=${STUB:-/usr/lib/systemd/boot/efi/linuxaa64.efi.stub}
INSTALLATION=${INSTALLATION:-pad2-debian}

if [ -z "${UKIFY:-}" ]; then
  if [ -x /usr/bin/ukify ]; then
    UKIFY=/usr/bin/ukify
  elif [ -x /usr/lib/systemd/ukify ]; then
    UKIFY=/usr/lib/systemd/ukify
  else
    echo "ukify not found (install systemd-ukify)" >&2
    exit 1
  fi
fi

[ ! -e "$OUT" ] || { echo "refusing existing $OUT" >&2; exit 1; }
[ -f "$STUB" ] || { echo "missing ARM64 systemd-stub at $STUB (install systemd-boot-efi)" >&2; exit 1; }

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

if [ -n "${LINUX_FILES:-}" ]; then
  FILES=$LINUX_FILES
  [ -f "$FILES/LINUX.BIN" ] || { echo "missing $FILES/LINUX.BIN" >&2; exit 1; }
else
  KDIR="$KDIR" FW="$FW" BT_ADDR="$BT_ADDR" \
    bash "$ROOT/uefi/menu/build-linux-files.sh" "$T/linux"
  FILES=$T/linux/files
fi

if [ -n "${KERNEL_RELEASE:-}" ]; then
  RELEASE=$KERNEL_RELEASE
elif [ -f "$KDIR/kernelrelease" ]; then
  RELEASE=$(tr -d '\n' < "$KDIR/kernelrelease")
elif [ -f "$KDIR/kernel.release" ]; then
  RELEASE=$(tr -d '\n' < "$KDIR/kernel.release")
else
  RELEASE=$(python3 -I - "$FILES/Image.efi" <<'PY'
import re, sys
from pathlib import Path
data = Path(sys.argv[1]).read_bytes()
m = re.search(rb'Linux version ([^\s]+)\s', data)
if not m:
    raise SystemExit('Could not extract Linux release from Image.efi')
print(m.group(1).decode('ascii'))
PY
)
fi

OSREL=$T/os-release
if [ -n "${OS_RELEASE:-}" ] && [ -f "$OS_RELEASE" ]; then
  cp "$OS_RELEASE" "$OSREL"
else
  cat > "$OSREL" <<'EOF'
PRETTY_NAME="Debian GNU/Linux 13 (trixie) — OnePlus Pad 2"
NAME="Debian GNU/Linux"
VERSION_ID="13"
VERSION="13 (trixie)"
VERSION_CODENAME=trixie
ID=debian
EOF
fi

python3 -I "$ROOT/uefi/menu/storage/build-standard-uki.py" \
  --files "$FILES" \
  --manifest "$FILES/LINUX.BIN" \
  --stub "$STUB" \
  --os-release "$OSREL" \
  --kernel-release "$RELEASE" \
  --ukify "$UKIFY" \
  --output-dir "$T/uki"

SHA=$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1]))["image_sha256"])' "$T/uki/verification.json")
NAME="${INSTALLATION}-${RELEASE}-${SHA:0:16}.efi"

mkdir -p "$OUT"
cp "$T/uki/PAD2-UKI-OFFLINE.efi" "$OUT/$NAME"
cp "$T/uki/verification.json" "$OUT/verification.json"
printf '%s\n' "$RELEASE" > "$OUT/kernelrelease"
printf '%s\n' "$NAME" > "$OUT/uki-filename"
(cd "$OUT" && shasum -a 256 "$NAME" > SHA256SUMS)
ls -lh "$OUT/$NAME"
echo "Built verified UKI: $OUT/$NAME ($RELEASE, sha256=${SHA:0:16}...)"
