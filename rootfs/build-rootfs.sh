#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Builds a minimal Debian (trixie, arm64) root filesystem image for caihong,
# for its internal `linux` partition (sda15; it was first served over NBD from the Mac).
# GNOME=1 adds GNOME 48 (gnome-core + gdm3) with an auto-login user "pad"
# (no password; root stays SSH-key only), 200 % scale, the panel extension and
# the refresh-rate extension.
# DEV=1 adds developer tools: docker.io, bpftrace, trace-cmd, apparmor
# (the kernel side is in linux/config-fragment; docs/DEBIAN.md "Developer tools").
# Wi-Fi credentials are never baked in (see docs/DEBIAN.md).
# Runs inside a debian:trixie container (no privileges needed):
#   build-rootfs.sh /out /src MODROOT FWDIR SSH_PUBKEY [SIZE]
#     /out       output dir: rootfs.img (ext4, sparse)
#     /src       this repository
#     MODROOT    kernel modroot (contains lib/modules/<release>)
#     FWDIR      firmware tree merged into /lib/firmware
#     SSH_PUBKEY public key allowed to log in as root
set -euo pipefail
OUT=$1; SRC=$2; MODROOT=$3; FWDIR=$4; PUBKEY=$5; SIZE=${6:-8G}
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq && apt-get install -y -qq mmdebstrap e2fsprogs gcc libc6-dev >/dev/null
R=/tmp/rootfs
rm -rf $R
PKGS=systemd-sysv,systemd-resolved,libnss-resolve,rsync,systemd-timesyncd,udev,dbus,kmod,iproute2,iputils-ping,iw,wpasupplicant,wireless-regdb,openssh-server,sudo,less,nano,ca-certificates,pciutils,usbutils,evtest,i2c-tools,procps,psmisc,file,curl,zstd,alsa-utils,alsa-ucm-conf,bluez,iperf3,ethtool,python3
# GNOME and the developer tools come with their Recommends (NetworkManager, Firefox,
# fonts, git, ...), as a plain `apt-get install` gives them; the base stays minimal.
# tuned-ppd stands in for power-profiles-daemon (no performance profile on this SoC)
EXTRA=
[ "${GNOME:-0}" = 1 ] && EXTRA="$EXTRA gnome-core gdm3 dconf-cli tuned-ppd python3-gi python3-gi-cairo"
[ "${DEV:-0}" = 1 ] && EXTRA="$EXTRA docker.io bpftrace trace-cmd apparmor v4l-utils gstreamer1.0-tools"
HOOK=()
[ -n "$EXTRA" ] && HOOK=(--customize-hook="chroot \"\$1\" apt-get install -y -q -o APT::Install-Recommends=true $EXTRA")
# trixie plus trixie-security: the image starts with the security updates and keeps getting them
# (mmdebstrap writes both lines into /etc/apt/sources.list). Before 2026-10-26 it had no security
# source at all: 61 updates were pending on the tablet, WebKitGTK and Firefox among them.
mmdebstrap --variant=minbase --include=$PKGS --components=main,non-free-firmware "${HOOK[@]}" trixie $R \
  http://deb.debian.org/debian "deb http://security.debian.org/debian-security trixie-security main non-free-firmware"
# kernel modules and firmware
cp -a "$MODROOT"/lib/modules $R/usr/lib/
KV=$(ls $R/usr/lib/modules | head -1)
chroot $R depmod "$KV"
mkdir -p $R/usr/lib/firmware && cp -a "$FWDIR"/. $R/usr/lib/firmware/
# speakers (linux/audio/README.md): UCM, WirePlumber's default volume, and this
# unit's calibration (tools/collect-audio-firmware.sh puts it in build/unit/, not in git)
U=$R/usr/share/alsa/ucm2
install -D -m 644 -t $U/Qualcomm/caihong "$SRC"/linux/audio/ucm2/Qualcomm/caihong/{caihong,HiFi}.conf
mkdir -p $U/conf.d/caihong && ln -sf ../../Qualcomm/caihong/caihong.conf $U/conf.d/caihong/caihong.conf
install -D -m 644 -t $R/etc/wireplumber/wireplumber.conf.d "$SRC/linux/audio/wireplumber/52-oneplus-pineapple.conf"
if [ -f "$SRC/build/unit/aw_cali.bin" ]; then
  install -D -m 644 "$SRC/build/unit/aw_cali.bin" $R/usr/lib/firmware/qcom/caihong/aw_cali.bin
else
  echo "warning: no build/unit/aw_cali.bin (tools/collect-audio-firmware.sh): the speakers stay muted" >&2
fi
# sensors (docs/DEBIAN.md "Sensors"): the ADSP sensor hub's userspace, built by
# linux/sensors/build-sensor-debs.sh from tools/collect-sensor-files.sh's output
# (build/sensors-debs/, not in git: caihong-sensors carries this unit's registry).
# iio-sensor-proxy 3.9-0caihong1 (with SSC) replaces trixie's 3.7 and is held.
if ls "$SRC"/build/sensors-debs/*.deb >/dev/null 2>&1; then
  mkdir -p $R/tmp/sensors-debs && cp "$SRC"/build/sensors-debs/*.deb $R/tmp/sensors-debs/
  chroot $R sh -c 'apt-get install -y -q /tmp/sensors-debs/*.deb' >/dev/null
  chroot $R apt-mark hold iio-sensor-proxy >/dev/null
  rm -rf $R/tmp/sensors-debs
else
  echo "warning: no build/sensors-debs (linux/sensors/build-sensor-debs.sh): no rotation or light sensor" >&2
fi
# Wi-Fi, Bluetooth, Iris firmware came with FWDIR (tools/collect-firmware.sh: the OEM Wi-Fi
# set in firmware/updates/, the other sets in firmware/caihong/wifi/); switch with
# caihong-wifi-fw. regulatory.db: the kernel only trusts the upstream signer (wens/sforshee
# keys compiled in), so use wireless-regdb's upstream file, not Debian's re-signed default.
chroot $R update-alternatives --set regulatory.db /lib/firmware/regulatory.db-upstream >/dev/null
install -m 755 "$SRC/linux/rootfs/wifi/caihong-wifi-fw" $R/usr/local/sbin/caihong-wifi-fw
# this unit's Wi-Fi MAC (build/unit/wlan_mac, from Android's settings; see collect-firmware.sh):
# ath12k only has the firmware's address (00:03:7f:..., OTP not programmed on this unit)
if [ -f "$SRC/build/unit/wlan_mac" ]; then
  mkdir -p $R/etc/systemd/network
  printf '[Match]\nType=wlan\nDriver=ath12k_wifi7_pci\n\n[Link]\nNamePolicy=keep kernel database onboard slot path\nAlternativeNamesPolicy=database onboard slot path\nMACAddressPolicy=none\nMACAddress=%s\n' \
    "$(cat "$SRC/build/unit/wlan_mac")" > $R/etc/systemd/network/10-caihong-wlan.link
fi
# crash minidumps (kernel 1037): copy a new dump from rawdump at boot, never erase it
install -m 755 "$SRC/linux/rootfs/crash/caihong-crash" $R/usr/local/sbin/caihong-crash
install -m 644 "$SRC/linux/rootfs/crash/caihong-crash-save.service" $R/etc/systemd/system/
chroot $R systemctl enable caihong-crash-save.service >/dev/null 2>&1
# shell-back temperature estimate (skrimix; kernel 1028 exposes it as shell_temp + the shell_back zone)
install -D -m 755 "$SRC/linux/rootfs/shell-back/caihong-shell-back" $R/usr/libexec/caihong-shell-back
install -D -m 644 "$SRC/linux/rootfs/shell-back/caihong-shell-back.service" $R/etc/systemd/system/caihong-shell-back.service
chroot $R systemctl enable caihong-shell-back.service >/dev/null 2>&1
# internal storage: hidden from udisks/GNOME and read-only except `linux` (docs/SAFETY.md rule 0)
install -D -m 644 "$SRC/linux/rootfs/udev/70-caihong-ufs.rules" $R/etc/udev/rules.d/70-caihong-ufs.rules
# power-off with a cable attached: leave ABL the stock allow_kpoc note so the PMIC's cable
# power-on becomes off-mode charging, not a normal boot (linux/rootfs/shutdown/caihong-kpoc)
install -D -m 755 "$SRC/linux/rootfs/shutdown/caihong-kpoc" $R/usr/lib/systemd/system-shutdown/caihong-kpoc
# plain restart: PMIC restart reason 0x28, so the UEFI menu counts down to Linux again
# (linux/rootfs/shutdown/caihong-restart)
install -D -m 755 "$SRC/linux/rootfs/shutdown/caihong-restart" $R/usr/lib/systemd/system-shutdown/caihong-restart
# cover closed: screen and touch off, outside any desktop session (linux/rootfs/lid/)
gcc -static -O2 -Wall -o $R/usr/local/sbin/caihong-lid "$SRC/linux/rootfs/lid/caihong-lid.c"
install -m 644 "$SRC/linux/rootfs/lid/caihong-lid.service" $R/etc/systemd/system/caihong-lid.service
chroot $R systemctl enable caihong-lid.service >/dev/null 2>&1
# power key: suspend while the screen is on, only wake it while blanked (linux/rootfs/powerkey/)
gcc -static -O2 -Wall -o $R/usr/local/sbin/caihong-powerkey "$SRC/linux/rootfs/powerkey/caihong-powerkey.c"
install -m 644 "$SRC/linux/rootfs/powerkey/caihong-powerkey.service" $R/etc/systemd/system/caihong-powerkey.service
# USB controller + combo PHY may runtime-suspend (needs the dual-role DTB; docs/research/2026-10-25-idle-power.md)
install -m 644 "$SRC/linux/rootfs/usb/81-caihong-usb-runtime-pm.rules" $R/etc/udev/rules.d/81-caihong-usb-runtime-pm.rules
chroot $R systemctl enable caihong-powerkey.service >/dev/null 2>&1
# identity
echo caihong > $R/etc/hostname
printf '127.0.0.1\tlocalhost\n127.0.1.1\tcaihong\n' > $R/etc/hosts
# root logs in with the project key only (no password)
mkdir -p $R/root/.ssh && install -m 600 "$PUBKEY" $R/root/.ssh/authorized_keys
chroot $R passwd -l root >/dev/null
# The root filesystem lives on NBD over usb0: never let networkd drop that address.
mkdir -p $R/etc/systemd/network
cat > $R/etc/systemd/network/10-usb0.network <<'EOF'
[Match]
Name=usb0

[Network]
Address=172.16.42.1/24
KeepConfiguration=yes
DHCPServer=yes

[DHCPServer]
PoolOffset=2
PoolSize=1
# a link to the Mac only: no gateway or DNS, or the Mac sends its internet traffic here
EmitRouter=no
EmitDNS=no
EOF
# mDNS only on Wi-Fi: announced on both usb0 and wlp1s0, avahi sees its own echo across the Mac
# and renames itself (caihong-2.local); the USB debug link has a fixed address (172.16.42.1)
sed -i 's/^#*deny-interfaces=.*/deny-interfaces=usb0/' $R/etc/avahi/avahi-daemon.conf 2>/dev/null || true
# Wi-Fi: NetworkManager on GNOME images (GNOME Settings, nmcli); networkd +
# wpa_supplicant@wlp1s0 on minimal ones. Never both: two supplicants on one
# interface deauthenticate each other (docs/DEBIAN.md "Networking").
if [ "${GNOME:-0}" = 1 ]; then
  mkdir -p $R/etc/NetworkManager/conf.d
  printf '[keyfile]\n# usb0 carries the NBD root; systemd-networkd owns it\nunmanaged-devices=interface-name:usb0\n' > $R/etc/NetworkManager/conf.d/10-caihong.conf
else
  cat > $R/etc/systemd/network/20-wlan.network <<'EOF'
[Match]
Name=wl*

[Network]
DHCP=yes
EOF
fi
chroot $R systemctl enable systemd-networkd ssh >/dev/null 2>&1
chroot $R systemctl disable systemd-networkd-wait-online >/dev/null 2>&1 || true
# mmdebstrap copies the build container's resolv.conf; resolved owns it on the tablet
[ -L $R/etc/resolv.conf ] || ln -sf ../run/systemd/resolve/stub-resolv.conf $R/etc/resolv.conf
chroot $R systemctl enable systemd-resolved systemd-timesyncd >/dev/null 2>&1
if [ "${GNOME:-0}" = 1 ]; then
  chroot $R useradd -m -s /bin/bash -c Pad -G video,input,render,audio pad
  chroot $R passwd -d pad >/dev/null
  sed -i 's/^#\? *AutomaticLoginEnable.*/AutomaticLoginEnable = true/; s/^#\? *AutomaticLogin *=.*/AutomaticLogin = pad/' $R/etc/gdm3/daemon.conf
  chroot $R systemctl set-default graphical.target >/dev/null
  # top bar clear of the rounded panel corners
  E=caihong-panel@caihong-boot
  mkdir -p $R/home/pad/.local/share/gnome-shell/extensions $R/etc/dconf/db/local.d $R/etc/dconf/profile
  cp -r "$SRC/linux/rootfs/gnome-shell-extensions/$E" $R/home/pad/.local/share/gnome-shell/extensions/
  printf "user-db:user\nsystem-db:local\n" > $R/etc/dconf/profile/user
  # refresh-rate policy and the rate in the top bar (docs/DEBIAN.md "Refresh-rate policy")
  RE=caihong-refresh@caihong-boot
  cp -r "$SRC/linux/rootfs/gnome-shell-extensions/$RE" $R/home/pad/.local/share/gnome-shell/extensions/
  chroot $R glib-compile-schemas /home/pad/.local/share/gnome-shell/extensions/$RE/schemas
  printf "[org/gnome/shell]\nenabled-extensions=['$E', '$RE']\n" > $R/etc/dconf/db/local.d/10-caihong
  chroot $R dconf update
  # 200 % scale for the session and the login screen (msm DSI-1, simpledrm None-1)
  install -D -m 644 "$SRC/linux/rootfs/monitors.xml" $R/home/pad/.config/monitors.xml
  G=$(chroot $R getent passwd Debian-gdm | cut -d: -f6)
  install -D -m 644 "$SRC/linux/rootfs/monitors.xml" $R$G/.config/monitors.xml
  chroot $R chown -R pad:pad /home/pad
  chroot $R chown -R Debian-gdm:Debian-gdm $G/.config
  # power profiles: tuned profiles behind GNOME's power-profiles API (docs/DEBIAN.md "Power profiles")
  mkdir -p $R/etc/tuned/profiles
  cp -r "$SRC"/linux/rootfs/tuned/caihong-* $R/etc/tuned/profiles/
  install -m 644 "$SRC/linux/rootfs/tuned/ppd.conf" $R/etc/tuned/ppd.conf
  # engineering monitor (tools/caihong-monitor/README.md)
  sh "$SRC/tools/caihong-monitor/install.sh" $R
  # everyday device settings: boot default, battery, display (tools/tablet-settings)
  sh "$SRC/tools/tablet-settings/install.sh" $R
  # Native System and Power rows, built by repro/build-gnome-settings.sh.
  settings_debs=${GNOME_SETTINGS_DEBS:-$SRC/build/repro/gnome-settings}
  if [ -d "$settings_debs" ]; then
    settings_binary=("$settings_debs"/gnome-control-center_*_arm64.deb)
    settings_data=("$settings_debs"/gnome-control-center-data_*_all.deb)
    if [ "${#settings_binary[@]}" != 1 ] || [ "${#settings_data[@]}" != 1 ] ||
       [ ! -f "${settings_binary[0]}" ] || [ ! -f "${settings_data[0]}" ]; then
      echo "Expected one GNOME Settings binary package and one data package in $settings_debs" >&2
      exit 1
    fi
    install -D -m 644 "${settings_binary[0]}" "$R/tmp/caihong-gnome-settings/gnome-control-center.deb"
    install -D -m 644 "${settings_data[0]}" "$R/tmp/caihong-gnome-settings/gnome-control-center-data.deb"
    chroot $R apt-get install -y -q /tmp/caihong-gnome-settings/gnome-control-center{,-data}.deb
    rm -r "$R/tmp/caihong-gnome-settings"
  elif [ -n "${GNOME_SETTINGS_DEBS:-}" ]; then
    echo "GNOME Settings package directory does not exist: $settings_debs" >&2
    exit 1
  fi
fi
# Sleep: s2idle with the power key, the cover and (on battery) idle; files in linux/rootfs/sleep.
# SUSPEND=0 for a root over NBD, which suspend takes down with the USB gadget: never
# suspend, the power key only blanks the screen.
mkdir -p $R/etc/systemd/logind.conf.d $R/etc/systemd/sleep.conf.d
if [ "${SUSPEND:-1}" = 1 ]; then
  chroot $R systemctl mask hibernate.target hybrid-sleep.target suspend-then-hibernate.target >/dev/null 2>&1
  install -m 644 "$SRC/linux/rootfs/sleep/logind-10-caihong.conf" $R/etc/systemd/logind.conf.d/10-caihong.conf
  install -m 644 "$SRC/linux/rootfs/sleep/sleep-10-caihong.conf" $R/etc/systemd/sleep.conf.d/10-caihong.conf
  # battery charge and SoC sleep counters in the journal at every suspend/resume
  mkdir -p $R/usr/lib/systemd/system-sleep
  install -m 755 "$SRC/linux/rootfs/sleep/caihong-sleep-log" $R/usr/lib/systemd/system-sleep/caihong-sleep-log
  if [ "${GNOME:-0}" = 1 ]; then
    install -m 644 "$SRC/linux/rootfs/sleep/dconf-20-caihong-power" $R/etc/dconf/db/local.d/20-caihong-power
    chroot $R dconf update
  fi
else
  chroot $R systemctl mask sleep.target suspend.target hibernate.target hybrid-sleep.target suspend-then-hibernate.target >/dev/null 2>&1
  printf '[Login]\nHandlePowerKey=ignore\nHandleSuspendKey=ignore\nHandleLidSwitch=ignore\nIdleAction=ignore\n' > $R/etc/systemd/logind.conf.d/10-caihong.conf
  if [ "${GNOME:-0}" = 1 ]; then
    printf "[org/gnome/settings-daemon/plugins/power]\nsleep-inactive-ac-type='nothing'\nsleep-inactive-battery-type='nothing'\npower-button-action='nothing'\n" > $R/etc/dconf/db/local.d/20-caihong-power
    chroot $R dconf update
  fi
fi
# root is mounted rw by the initramfs; nothing else to mount
printf 'tmpfs /tmp tmpfs defaults,nosuid,nodev 0 0\n' > $R/etc/fstab
# do not let shutdown kill the NBD client before the root is unmounted
mkdir -p $R/etc/systemd/system.conf.d
printf '[Manager]\nDefaultTimeoutStopSec=15s\n' > $R/etc/systemd/system.conf.d/10-caihong.conf
# the UEFI menu's saved-entry store tool, used by Tablet Settings (linux/rootfs/bootnext/caihong-boot)
gcc -static -O2 -Wall -o $R/usr/local/sbin/boot-store-tool "$SRC/uefi/menu/storage/boot-store-tool.c"
# nothing on this device may flash firmware (docs/SAFETY.md): no fwupd
chroot $R systemctl mask fwupd.service fwupd-refresh.service fwupd-refresh.timer >/dev/null 2>&1
# Docker starts on first use (docker.socket), not at every boot
if [ "${DEV:-0}" = 1 ]; then chroot $R systemctl disable docker.service >/dev/null 2>&1; fi
# Optional offline integration of the rebuilt camera/desktop/sleep packages.
[ -z "${ROOTFS_HOOK:-}" ] || bash "$ROOTFS_HOOK" "$R" "$SRC" "$OUT"
chroot $R apt-get clean
rm -rf $R/var/lib/apt/lists/*
rm -f $OUT/rootfs.img
truncate -s "$SIZE" $OUT/rootfs.img
mkfs.ext4 -q -L caihong-root -d $R $OUT/rootfs.img
ls -lsh $OUT/rootfs.img
echo "kernel modules: $KV"
