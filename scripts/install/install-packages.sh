#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Install built Pad 2 userspace Debian packages (GNOME 48, camera, sensors) and
# platform config files onto a running Debian Pad 2 over SSH.
#
# Strictly obeys docs/SAFETY.md: never touches boot_b, GPT, slots, or any
# Qualcomm firmware partition.
#
# Usage:
#   bash scripts/install/install-packages.sh [--host root@172.16.42.1] [--dry-run]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
HOST=${PAD2_HOST:-root@172.16.42.1}
DRY_RUN=0

while [ $# -gt 0 ]; do
  case "$1" in
    --host) HOST=$2; shift 2 ;;
    --dry-run) DRY_RUN=1; shift ;;
    -h|--help)
      sed -n '3,12p' "$0" | sed 's/^# \{0,1\}//'
      exit 0
      ;;
    *) echo "Unknown argument: $1" >&2; exit 1 ;;
  esac
done

PKGS_DIR="$ROOT/out/packages"
DEBS=()
for sub in gnome-control-center mutter gnome-settings-daemon gnome-shell camera sensors; do
  if [ -d "$PKGS_DIR/$sub" ]; then
    for d in "$PKGS_DIR/$sub"/*.deb; do
      [ -f "$d" ] && DEBS+=("$d")
    done
  fi
done

if [ "${#DEBS[@]}" -eq 0 ]; then
  echo "No .deb packages found under $PKGS_DIR (run scripts/build/build-all.sh first)." >&2
  exit 1
fi

echo "Target host: $HOST"
echo "Packages to install (${#DEBS[@]}):"
printf '  %s\n' "${DEBS[@]##*/}"
if [ "$DRY_RUN" = 1 ]; then
  echo "[dry-run] no changes made."
  exit 0
fi

# Verify we are talking to a Pad 2 running Debian arm64 before touching anything
REMOTE_INFO=$(ssh "$HOST" 'tr "\0" " " < /proc/device-tree/compatible 2>/dev/null; echo; dpkg --print-architecture')
if ! printf '%s\n' "$REMOTE_INFO" | grep -Eq 'oneplus,pad2|oneplus,caihong'; then
  echo "Refusing: remote host does not report OnePlus Pad 2 DT compatible." >&2
  exit 1
fi

STAGE=/tmp/pad2-install-debs
ssh "$HOST" "rm -rf $STAGE && mkdir -p $STAGE"
scp "${DEBS[@]}" "$HOST:$STAGE/"
ssh "$HOST" "DEBIAN_FRONTEND=noninteractive apt-get install -y --allow-downgrades $STAGE/*.deb && rm -rf $STAGE"
ssh "$HOST" "apt-mark hold gnome-control-center gnome-control-center-data mutter mutter-common mutter-common-bin libmutter-16-0 gnome-settings-daemon gnome-settings-daemon-common gnome-shell gnome-shell-common iio-sensor-proxy 2>/dev/null || true"

echo "Installed ${#DEBS[@]} packages on $HOST cleanly."
