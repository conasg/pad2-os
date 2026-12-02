#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Build a Debian Trixie (arm64) root filesystem image for OnePlus Pad 2 (caihong).
#
# Usage (inside a debian:trixie arm64 container, invoked by scripts/build/build-rootfs.sh):
#   build-rootfs.sh /out /src MODROOT FWDIR SSH_PUBKEY [SIZE]
#
# Environment flags:
#   GNOME=1     Install GNOME 48 desktop + Pad 2 patched GNOME .debs (default: 1)
#   DEV=1       Install developer/debugging tools (docker.io, bpftrace, v4l-utils, ...)
#   SUSPEND=1   Enable s2idle suspend (default: 1)
#   PKGS_DIR    Directory containing built .debs (default: $SRC/out/packages)
set -euo pipefail

OUT=$1; SRC=$2; MODROOT=$3; FWDIR=$4; PUBKEY=$5; SIZE=${6:-10G}
GNOME=${GNOME:-1}
DEV=${DEV:-0}
SUSPEND=${SUSPEND:-1}
VDEC=${VDEC:-1}
PKGS_DIR=${PKGS_DIR:-$SRC/out/packages}
export DEBIAN_FRONTEND=noninteractive

apt-get update -qq && apt-get install -y -qq mmdebstrap e2fsprogs gcc libc6-dev >/dev/null
R=/tmp/rootfs
rm -rf "$R"

PKGS=systemd-sysv,systemd-resolved,libnss-resolve,rsync,systemd-timesyncd,udev,dbus,kmod,iproute2,iputils-ping,iw,wpasupplicant,wireless-regdb,openssh-server,sudo,less,nano,ca-certificates,pciutils,usbutils,evtest,i2c-tools,procps,psmisc,file,curl,zstd,alsa-utils,alsa-ucm-conf,bluez,iperf3,ethtool,python3,dosfstools,systemd-ukify,systemd-boot-efi
EXTRA=
[ "$GNOME" = 1 ] && EXTRA="$EXTRA gnome-core gdm3 dconf-cli tuned-ppd python3-gi python3-gi-cairo"
[ "$DEV" = 1 ] && EXTRA="$EXTRA docker.io bpftrace trace-cmd apparmor v4l-utils gstreamer1.0-tools"
HOOK=()
[ -n "$EXTRA" ] && HOOK=(--customize-hook="chroot \"\$1\" apt-get install -y -q -o APT::Install-Recommends=true $EXTRA")

mmdebstrap --variant=minbase --include="$PKGS" --components=main,non-free-firmware "${HOOK[@]}" trixie "$R" \
  http://deb.debian.org/debian "deb http://security.debian.org/debian-security trixie-security main non-free-firmware"

# Kernel modules (includes in-tree qcom_camera_icp, qcom-camera-icp-bps, caihong_skin_control)
cp -a "$MODROOT"/lib/modules "$R/usr/lib/"
KV=$(ls "$R/usr/lib/modules" | head -1)
chroot "$R" depmod "$KV"

# Runtime firmware tree
mkdir -p "$R/usr/lib/firmware"
cp -a "$FWDIR"/. "$R/usr/lib/firmware/"
rm -f "$R/usr/lib/firmware/.gitkeep"

# Skin thermal control module config + systemd loader (loads after GPU/cpufreq probe)
install -D -m 644 "$SRC/rootfs/modprobe.d/caihong-skin.conf" "$R/etc/modprobe.d/caihong-skin.conf"
install -D -m 644 "$SRC/rootfs/systemd/caihong-skin-control.service" "$R/etc/systemd/system/caihong-skin-control.service"
chroot "$R" systemctl enable caihong-skin-control.service >/dev/null

# Speakers: UCM, WirePlumber default volume, and per-unit AW88399 calibration
U=$R/usr/share/alsa/ucm2
install -D -m 644 -t "$U/Qualcomm/caihong" "$SRC"/rootfs/audio/ucm2/Qualcomm/caihong/{caihong,HiFi}.conf
mkdir -p "$U/conf.d/caihong"
ln -sf ../../Qualcomm/caihong/caihong.conf "$U/conf.d/caihong/caihong.conf"
install -D -m 644 -t "$R/etc/wireplumber/wireplumber.conf.d" "$SRC/rootfs/audio/wireplumber/52-oneplus-pineapple.conf"
if [ -f "$SRC/blobs/unit/aw_cali.bin" ]; then
  install -D -m 644 "$SRC/blobs/unit/aw_cali.bin" "$R/usr/lib/firmware/qcom/caihong/aw_cali.bin"
elif [ ! -f "$R/usr/lib/firmware/qcom/caihong/aw_cali.bin" ]; then
  echo "warning: no blobs/unit/aw_cali.bin: speakers will remain muted" >&2
fi

# Helper to install a directory of local .debs inside the rootfs
install_deb_dir() {
  local dir=$1 hold_list=${2:-}
  if [ -d "$dir" ] && ls "$dir"/*.deb >/dev/null 2>&1; then
    mkdir -p "$R/tmp/local-debs"
    cp "$dir"/*.deb "$R/tmp/local-debs/"
    chroot "$R" sh -c 'apt-get install -y -q /tmp/local-debs/*.deb' >/dev/null
    if [ -n "$hold_list" ]; then
      chroot "$R" apt-mark hold $hold_list >/dev/null || true
    fi
    rm -rf "$R/tmp/local-debs"
    return 0
  fi
  return 1
}

# Sensors (ADSP SSC hub + iio-sensor-proxy 3.9)
if ! install_deb_dir "$PKGS_DIR/sensors" "iio-sensor-proxy"; then
  echo "warning: no $PKGS_DIR/sensors/*.deb: no auto-rotation or ambient light sensor" >&2
fi

# Unified camera stack (hardware ISP + continuous AF + GTK4 app)
if ! install_deb_dir "$PKGS_DIR/camera"; then
  echo "warning: no $PKGS_DIR/camera/*.deb: camera stack not installed" >&2
fi

# Wi-Fi regulatory.db (upstream signed) + per-unit Wi-Fi MAC
chroot "$R" update-alternatives --set regulatory.db /lib/firmware/regulatory.db-upstream >/dev/null
if [ -f "$SRC/blobs/unit/wlan_mac" ]; then
  mkdir -p "$R/etc/systemd/network"
  printf '[Match]\nType=wlan\nDriver=ath12k_wifi7_pci\n\n[Link]\nNamePolicy=keep kernel database onboard slot path\nAlternativeNamesPolicy=database onboard slot path\nMACAddressPolicy=none\nMACAddress=%s\n' \
    "$(cat "$SRC/blobs/unit/wlan_mac")" > "$R/etc/systemd/network/10-caihong-wlan.link"
fi

# Platform daemons & hooks
install -D -m 755 "$SRC/cli/caihong-crash/caihong-crash" "$R/usr/local/sbin/caihong-crash"
install -D -m 644 "$SRC/cli/caihong-crash/caihong-crash-save.service" "$R/etc/systemd/system/caihong-crash-save.service"
chroot "$R" systemctl enable caihong-crash-save.service >/dev/null 2>&1

install -D -m 755 "$SRC/cli/caihong-shell-back/caihong-shell-back" "$R/usr/libexec/caihong-shell-back"
install -D -m 644 "$SRC/cli/caihong-shell-back/caihong-shell-back.service" "$R/etc/systemd/system/caihong-shell-back.service"
chroot "$R" systemctl enable caihong-shell-back.service >/dev/null 2>&1

install -D -m 755 "$SRC/cli/caihong-speaker-rotation/caihong-speaker-rotation" "$R/usr/libexec/caihong-speaker-rotation"
install -D -m 644 "$SRC/cli/caihong-speaker-rotation/caihong-speaker-rotation.service" "$R/etc/systemd/system/caihong-speaker-rotation.service"
chroot "$R" systemctl enable caihong-speaker-rotation.service >/dev/null 2>&1

install -D -m 755 "$SRC/cli/caihong-rtc-offset/caihong-rtc-offset" "$R/usr/libexec/caihong-rtc-offset"
install -D -m 644 "$SRC/cli/caihong-rtc-offset/caihong-rtc-offset.service" "$R/etc/systemd/system/caihong-rtc-offset.service"
install -D -m 644 "$SRC/cli/caihong-rtc-offset/caihong-rtc-offset-save.service" "$R/etc/systemd/system/caihong-rtc-offset-save.service"
install -D -m 644 "$SRC/cli/caihong-rtc-offset/caihong-rtc-offset-save.timer" "$R/etc/systemd/system/caihong-rtc-offset-save.timer"
chroot "$R" systemctl enable caihong-rtc-offset.service caihong-rtc-offset-save.timer >/dev/null 2>&1

gcc -static -O2 -Wall -Wextra -Werror -o "$R/usr/local/sbin/caihong-powerkey" "$SRC/cli/caihong-powerkey/caihong-powerkey.c"
install -D -m 644 "$SRC/cli/caihong-powerkey/caihong-powerkey.service" "$R/etc/systemd/system/caihong-powerkey.service"
chroot "$R" systemctl enable caihong-powerkey.service >/dev/null 2>&1

install -D -m 755 "$SRC/cli/caihong-pogo-bt/caihong-pogo-bt" "$R/usr/libexec/caihong-pogo-bt"
install -D -m 644 "$SRC/cli/caihong-pogo-bt/caihong-pogo-bt.service" "$R/etc/systemd/system/caihong-pogo-bt.service"
install -D -m 644 "$SRC/rootfs/udev/90-caihong-pogo-bt.rules" "$R/etc/udev/rules.d/90-caihong-pogo-bt.rules"

# Internal storage protection (SAFETY.md) & USB runtime PM
install -D -m 644 "$SRC/rootfs/udev/70-caihong-ufs.rules" "$R/etc/udev/rules.d/70-caihong-ufs.rules"
install -D -m 644 "$SRC/rootfs/udev/81-caihong-usb-runtime-pm.rules" "$R/etc/udev/rules.d/81-caihong-usb-runtime-pm.rules"

# Shutdown hooks: allow_kpoc flag + PMIC restart reason 0x28
install -D -m 755 "$SRC/rootfs/hooks/caihong-kpoc" "$R/usr/lib/systemd/system-shutdown/caihong-kpoc"
install -D -m 755 "$SRC/rootfs/hooks/caihong-restart" "$R/usr/lib/systemd/system-shutdown/caihong-restart"

# Identity & SSH
echo caihong > "$R/etc/hostname"
printf '127.0.0.1\tlocalhost\n127.0.1.1\tcaihong\n' > "$R/etc/hosts"
mkdir -p "$R/root/.ssh" && install -m 600 "$PUBKEY" "$R/root/.ssh/authorized_keys"
chroot "$R" passwd -l root >/dev/null

# USB gadget debug network (usb0) + Wi-Fi
mkdir -p "$R/etc/systemd/network"
cat > "$R/etc/systemd/network/10-usb0.network" <<'EOF'
[Match]
Name=usb0

[Network]
Address=172.16.42.1/24
KeepConfiguration=yes
DHCPServer=yes

[DHCPServer]
PoolOffset=2
PoolSize=1
EmitRouter=no
EmitDNS=no
EOF
sed -i 's/^#*deny-interfaces=.*/deny-interfaces=usb0/' "$R/etc/avahi/avahi-daemon.conf" 2>/dev/null || true

if [ "$GNOME" = 1 ]; then
  mkdir -p "$R/etc/NetworkManager/conf.d"
  printf '[keyfile]\nunmanaged-devices=interface-name:usb0\n' > "$R/etc/NetworkManager/conf.d/10-caihong.conf"
else
  cat > "$R/etc/systemd/network/20-wlan.network" <<'EOF'
[Match]
Name=wl*

[Network]
DHCP=yes
EOF
fi
chroot "$R" systemctl enable systemd-networkd ssh >/dev/null 2>&1
chroot "$R" systemctl disable systemd-networkd-wait-online >/dev/null 2>&1 || true
[ -L "$R/etc/resolv.conf" ] || ln -sf ../run/systemd/resolve/stub-resolv.conf "$R/etc/resolv.conf"
chroot "$R" systemctl enable systemd-resolved systemd-timesyncd >/dev/null 2>&1

# Desktop (GNOME 48 + Pad 2 patched packages + apps)
if [ "$GNOME" = 1 ]; then
  chroot "$R" useradd -m -s /bin/bash -c Pad -G video,input,render,audio pad
  chroot "$R" passwd -d pad >/dev/null
  sed -i 's/^#\? *AutomaticLoginEnable.*/AutomaticLoginEnable = true/; s/^#\? *AutomaticLogin *=.*/AutomaticLogin = pad/' "$R/etc/gdm3/daemon.conf"
  chroot "$R" systemctl set-default graphical.target >/dev/null

  # Top bar clear of rounded panel corners (caihong-refresh retired in favour of native DRM/Mutter VRR)
  E=caihong-panel@caihong-boot
  mkdir -p "$R/home/pad/.local/share/gnome-shell/extensions" "$R/etc/dconf/db/local.d" "$R/etc/dconf/profile"
  cp -r "$SRC/gnome/extensions/$E" "$R/home/pad/.local/share/gnome-shell/extensions/"
  printf "user-db:user\nsystem-db:local\n" > "$R/etc/dconf/profile/user"
  printf "[org/gnome/shell]\nenabled-extensions=['$E']\n" > "$R/etc/dconf/db/local.d/10-caihong"
  chroot "$R" dconf update

  # 200 % scale for session and GDM
  install -D -m 644 "$SRC/rootfs/monitors.xml" "$R/home/pad/.config/monitors.xml"
  G=$(chroot "$R" getent passwd Debian-gdm | cut -d: -f6)
  install -D -m 644 "$SRC/rootfs/monitors.xml" "$R$G/.config/monitors.xml"
  chroot "$R" chown -R pad:pad /home/pad
  chroot "$R" chown -R Debian-gdm:Debian-gdm "$G/.config"

  # Power profiles (tuned-ppd)
  mkdir -p "$R/etc/tuned/profiles"
  cp -r "$SRC"/rootfs/tuned/caihong-* "$R/etc/tuned/profiles/"
  install -m 644 "$SRC/rootfs/tuned/ppd.conf" "$R/etc/tuned/ppd.conf"

  # Pad 2 apps (caihong-monitor + tablet-settings + caihong-boot units)
  sh "$SRC/apps/caihong-monitor/install.sh" "$R"
  sh "$SRC/apps/tablet-settings/install.sh" "$R"

  # Patched GNOME 48 packages (built by gnome/build-deb.sh)
  install_deb_dir "$PKGS_DIR/gnome-control-center" "gnome-control-center gnome-control-center-data" || \
    echo "warning: no $PKGS_DIR/gnome-control-center/*.deb" >&2
  install_deb_dir "$PKGS_DIR/mutter" "mutter mutter-common mutter-common-bin libmutter-16-0" || \
    echo "warning: no $PKGS_DIR/mutter/*.deb" >&2
  install_deb_dir "$PKGS_DIR/gnome-settings-daemon" "gnome-settings-daemon gnome-settings-daemon-common" || \
    echo "warning: no $PKGS_DIR/gnome-settings-daemon/*.deb" >&2
  install_deb_dir "$PKGS_DIR/gnome-shell" "gnome-shell gnome-shell-common" || \
    echo "warning: no $PKGS_DIR/gnome-shell/*.deb" >&2

  # Hardware video decode on Iris VPU33 (GStreamer V4L2 + pinned RPi FFmpeg DRM-PRIME & Chromium V4L2)
  if [ "$VDEC" = 1 ]; then
    install -D -m 644 "$SRC/rootfs/vdec/raspberrypi-archive-keyring.gpg" "$R/usr/share/keyrings/raspberrypi-archive-keyring.gpg"
    install -D -m 644 "$SRC/rootfs/vdec/raspberrypi.sources" "$R/etc/apt/sources.list.d/raspberrypi.sources"
    install -D -m 644 "$SRC/rootfs/vdec/50-raspberrypi-pin" "$R/etc/apt/preferences.d/50-raspberrypi-pin"
    install -D -m 644 "$SRC/rootfs/vdec/firefox-policies.json" "$R/etc/firefox/policies/policies.json"
    install -D -m 644 "$SRC/rootfs/vdec/chromium-wayland.conf" "$R/etc/chromium.d/50-caihong-wayland"
    install -D -m 755 "$SRC/cli/caihong-vdec-check/caihong-vdec-check" "$R/usr/local/bin/caihong-vdec-check"
    chroot "$R" apt-get update -qq
    chroot "$R" apt-get install -y -q --no-install-recommends \
      gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-libav \
      gstreamer1.0-gtk4 gstreamer1.0-tools v4l-utils showtime epiphany-browser \
      ffmpeg libavcodec61 libavdevice61 libavfilter10 libavformat61 libavutil59 \
      libpostproc58 libswresample5 libswscale8 chromium chromium-l10n
  fi
fi

# Sleep configuration (s2idle via logind + powerkey + sleep-log)
mkdir -p "$R/etc/systemd/logind.conf.d" "$R/etc/systemd/sleep.conf.d"
if [ "$SUSPEND" = 1 ]; then
  chroot "$R" systemctl mask hibernate.target hybrid-sleep.target suspend-then-hibernate.target >/dev/null 2>&1
  install -m 644 "$SRC/rootfs/sleep/logind-10-caihong.conf" "$R/etc/systemd/logind.conf.d/10-caihong.conf"
  install -m 644 "$SRC/rootfs/sleep/sleep-10-caihong.conf" "$R/etc/systemd/sleep.conf.d/10-caihong.conf"
  install -D -m 755 "$SRC/rootfs/hooks/caihong-sleep-log" "$R/usr/lib/systemd/system-sleep/caihong-sleep-log"
  if [ "$GNOME" = 1 ]; then
    install -m 644 "$SRC/rootfs/sleep/dconf-20-caihong-power" "$R/etc/dconf/db/local.d/20-caihong-power"
    chroot "$R" dconf update
  fi
else
  chroot "$R" systemctl mask sleep.target suspend.target hibernate.target hybrid-sleep.target suspend-then-hibernate.target >/dev/null 2>&1
  printf '[Login]\nHandlePowerKey=ignore\nHandleSuspendKey=ignore\nHandleLidSwitch=ignore\nIdleAction=ignore\n' > "$R/etc/systemd/logind.conf.d/10-caihong.conf"
  if [ "$GNOME" = 1 ]; then
    printf "[org/gnome/settings-daemon/plugins/power]\nsleep-inactive-ac-type='nothing'\nsleep-inactive-battery-type='nothing'\npower-button-action='nothing'\n" > "$R/etc/dconf/db/local.d/20-caihong-power"
    chroot "$R" dconf update
  fi
fi

mkdir -p "$R/boot"
cat > "$R/etc/fstab" <<'EOF'
tmpfs /tmp tmpfs defaults,nosuid,nodev 0 0
PARTLABEL=esp /boot vfat ro,noauto,x-systemd.automount,x-systemd.idle-timeout=15s,nodev,nosuid,noexec,nofail 0 0
EOF
mkdir -p "$R/etc/systemd/system.conf.d"
printf '[Manager]\nDefaultTimeoutStopSec=15s\n' > "$R/etc/systemd/system.conf.d/10-caihong.conf"

install -D -m 644 "$SRC/rootfs/etc/libinput/local-overrides.quirks" "$R/etc/libinput/local-overrides.quirks"
# UEFI boot-entry store tool, UKI update helpers, and kernel-install plugin
gcc -static -O2 -Wall -Wextra -Werror -o "$R/usr/local/sbin/boot-store-tool" "$SRC/uefi/src/storage/boot-store-tool.c"
install -D -m 755 "$SRC/cli/caihong-boot/caihong-uki.py" "$R/usr/local/lib/caihong-boot/caihong-uki.py"
install -D -m 644 "$SRC/uefi/boot/verify-uki.py" "$R/usr/local/lib/caihong-boot/verify-uki.py"
install -D -m 644 "$SRC/uefi/boot/managed-entries.py" "$R/usr/local/lib/caihong-boot/managed-entries.py"
install -D -m 755 "$SRC/rootfs/etc/kernel/install.d/90-caihong-uki.install" "$R/etc/kernel/install.d/90-caihong-uki.install"
install -D -m 644 "$SRC/uefi/boot/linux-cmdline.txt" "$R/etc/kernel/cmdline"

# Never allow fwupd to touch firmware partitions (SAFETY.md)
chroot "$R" systemctl mask fwupd.service fwupd-refresh.service fwupd-refresh.timer >/dev/null 2>&1
if [ "$DEV" = 1 ]; then chroot "$R" systemctl disable docker.service >/dev/null 2>&1; fi

[ -z "${ROOTFS_HOOK:-}" ] || bash "$ROOTFS_HOOK" "$R" "$SRC" "$OUT"

chroot "$R" apt-get clean
rm -rf "$R/var/lib/apt/lists/"*
rm -f "$OUT/rootfs.img"
truncate -s "$SIZE" "$OUT/rootfs.img"
mkfs.ext4 -q -L caihong-root -d "$R" "$OUT/rootfs.img"
ls -lsh "$OUT/rootfs.img"
echo "kernel modules: $KV"
