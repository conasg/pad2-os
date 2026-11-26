#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build ALL userspace packages (GNOME 48 patches, unified camera, ADSP sensors)
# into out/packages/ for the OnePlus Pad 2.
#
# Usage:
#   bash scripts/build/build-all.sh [--skip-gnome] [--skip-camera] [--skip-sensors]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
DO_GNOME=1
DO_CAMERA=1
DO_SENSORS=1

while [ $# -gt 0 ]; do
  case "$1" in
    --skip-gnome) DO_GNOME=0; shift ;;
    --skip-camera) DO_CAMERA=0; shift ;;
    --skip-sensors) DO_SENSORS=0; shift ;;
    *) echo "Unknown argument: $1" >&2; exit 1 ;;
  esac
done

[ "$DO_GNOME" = 1 ] && bash "$ROOT/gnome/build-deb.sh" all
[ "$DO_CAMERA" = 1 ] && bash "$ROOT/scripts/build/build-camera.sh"
[ "$DO_SENSORS" = 1 ] && bash "$ROOT/scripts/build/build-sensors.sh"

echo "Built packages under $ROOT/out/packages/:"
find "$ROOT/out/packages" -maxdepth 2 -name '*.deb' | sort
