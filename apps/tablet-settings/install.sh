#!/bin/sh
# Installs Tablet Settings and its boot-menu units into a root filesystem (default: /).
#   install.sh [ROOT]      (from linux/build-rootfs.sh, or on the tablet as root)
set -e
R=${1:-}
T=$(dirname "$0")
B=$T/../../linux/rootfs/bootnext
install -D -m 755 "$T/tablet-settings.py" "$R/usr/local/bin/tablet-settings"
install -D -m 644 "$T/tablet-settings.desktop" "$R/usr/share/applications/tablet-settings.desktop"
install -D -m 755 "$B/caihong-boot" "$R/usr/local/sbin/caihong-boot"
# boot-store-tool (uefi/menu/storage/boot-store-tool.c, static arm64): built by
# linux/build-rootfs.sh; on the tablet pass a prebuilt one as BOOT_STORE_TOOL.
[ -n "${BOOT_STORE_TOOL:-}" ] && install -D -m 755 "$BOOT_STORE_TOOL" "$R/usr/local/sbin/boot-store-tool"
for u in "$B"/*.service; do install -D -m 644 "$u" "$R/etc/systemd/system/$(basename "$u")"; done
install -D -m 644 "$B/50-caihong-boot.rules" "$R/etc/polkit-1/rules.d/50-caihong-boot.rules"
if [ -z "$R" ]; then
  systemctl daemon-reload
  systemctl enable --now caihong-boot-status.service
else
  chroot "$R" systemctl enable caihong-boot-status.service >/dev/null 2>&1 || true
fi
