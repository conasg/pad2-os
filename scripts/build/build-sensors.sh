#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the OnePlus Pad 2 ADSP sensor-hub Debian arm64 packages.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:-$ROOT/out/packages/sensors}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)

exec docker run --rm --platform linux/arm64 \
  -v "$ROOT:/src:ro" \
  -v "$OUT:/out" \
  debian:trixie bash /src/cli/caihong-sensors/build-sensor-debs.sh /out /src
