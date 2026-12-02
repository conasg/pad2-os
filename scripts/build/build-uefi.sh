#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the OnePlus Pad 2 zero-blob open-source UEFI Shelf boot image from source.
#
# Usage:
#   PAD2_STOCK_BOOT=/path/to/stock-boot.img bash scripts/build/build-uefi.sh [OUTDIR]
#   bash scripts/build/build-uefi.sh --stock /path/to/stock-boot.img --force
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
exec python3 "$ROOT/uefi/build.py" "$@"
