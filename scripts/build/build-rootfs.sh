#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the Debian Trixie arm64 rootfs image for OnePlus Pad 2 (caihong).
#
# Usage:
#   SSH_PUBKEY=~/.ssh/id_ed25519.pub bash scripts/build/build-rootfs.sh [OUTDIR]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:-$ROOT/out/rootfs}
MODROOT=${MODROOT:-$ROOT/out/kernel/modroot}
FWDIR=${FWDIR:-$ROOT/blobs/firmware}
SSH_PUBKEY=${SSH_PUBKEY:-$HOME/.ssh/id_ed25519.pub}
SIZE=${SIZE:-10G}

[ -d "$MODROOT/lib/modules" ] || { echo "Missing kernel modules at $MODROOT (run scripts/build/build-kernel.sh first)" >&2; exit 1; }
[ -d "$FWDIR/qcom" ] || { echo "Missing firmware blobs at $FWDIR" >&2; exit 1; }
[ -f "$SSH_PUBKEY" ] || { echo "Missing SSH public key at $SSH_PUBKEY (set SSH_PUBKEY=...)" >&2; exit 1; }

mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
MODROOT=$(cd "$MODROOT" && pwd)
FWDIR=$(cd "$FWDIR" && pwd)

exec docker run --rm --platform linux/arm64 \
  -v "$ROOT:/src:ro" \
  -v "$OUT:/out" \
  -v "$MODROOT:/modroot:ro" \
  -v "$FWDIR:/fw:ro" \
  -v "$SSH_PUBKEY:/pubkey.pub:ro" \
  -e "GNOME=${GNOME:-1}" \
  -e "DEV=${DEV:-0}" \
  -e "SUSPEND=${SUSPEND:-1}" \
  debian:trixie bash /src/rootfs/build-rootfs.sh /out /src /modroot /fw /pubkey.pub "$SIZE"
