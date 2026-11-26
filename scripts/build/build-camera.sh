#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build the unified OnePlus Pad 2 camera Debian package.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
exec bash "$ROOT/camera/build-deb.sh" "$@"
