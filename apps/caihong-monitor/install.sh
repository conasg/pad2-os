#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Install caihong-monitor into a root filesystem (default /, or the rootfs
# being built: install.sh $R). Needs python3-gi and python3-gi-cairo there.
set -e
R=${1:-}
D=$(cd "$(dirname "$0")" && pwd)
install -D -m 755 "$D/caihong-monitor.py" "$R/usr/local/bin/caihong-monitor"
install -D -m 644 "$D/caihong-monitor.desktop" "$R/usr/local/share/applications/caihong-monitor.desktop"
# The pad user may run (only) this tool as root, for debugfs, keeping the
# Wayland session variables.
install -D -m 440 /dev/stdin "$R/etc/sudoers.d/caihong-monitor" <<'S'
Defaults!/usr/local/bin/caihong-monitor env_keep += "WAYLAND_DISPLAY XDG_RUNTIME_DIR DISPLAY XAUTHORITY"
pad ALL=(root) NOPASSWD: /usr/local/bin/caihong-monitor
S
