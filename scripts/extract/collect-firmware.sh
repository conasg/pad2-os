#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Collects the firmware Linux needs on caihong into build/ (proprietary; this
# personal repo commits build/rootfs-fw and build/firmware-initramfs, never
# build/unit/). Sources:
#   - the device backup's inventory/firmware (copied off the tablet's own
#     partitions): ADSP/CDSP, Adreno GPU, OEM Wi-Fi (kiwi), Bluetooth, Iris,
#     camera ICP;
#     NT36532 touch from its live DTB
#   - the stock OTA package (OTA): Wi-Fi board data and regdb from the odm
#     partition, cached in build/stock-1301/odm-wifi/
#   - the versioned linux-firmware baseline in inputs/: ath12k WCN7850 Wi-Fi
#   - speakers: tools/collect-audio-firmware.sh (AW88261 profiles, topology,
#     and this unit's calibration into build/unit/, which stays out of git)
#   - this unit's Bluetooth address (backup getprop) -> build/unit/bt_bdaddr,
#     WLAN_MAC=xx:xx:xx:xx:xx:xx (read in Android) -> build/unit/wlan_mac
#
#   [WIFI_FW=oem|hybrid|oem-mnt|hybrid-mnt|upstream] [WLAN_MAC=..] tools/collect-firmware.sh [BACKUP_FIRMWARE_DIR]
#
# WIFI_FW: the Wi-Fi set in /lib/firmware/updates/ath12k/WCN7850/hw2.0/, which the
# kernel searches before linux-firmware's files in /lib/firmware/ath12k/...:
#   oem            OnePlus WLAN.HMT.2.0-01788 (amss20.bin, phy_ucode20.elf) + the ODM
#                  board data and regdb, as stock Android runs it (needs patch 1030).
#                  Transmits at 4 dBm on Linux, 27 % less upload (docs/STATUS.md,
#                  "Wi-Fi firmware comparison"), until we configure it as Android does
#   hybrid         linux-firmware's WLAN.HMT.1.1.c7 + the ODM board data
#   upstream (default)  nothing in updates/: linux-firmware only (generic board data)
# Every set is also installed in /lib/firmware/caihong/wifi/; on the tablet,
# `caihong-wifi-fw oem|hybrid|upstream` switches (from the next boot).
#
# Output:
#   build/rootfs-fw/           -> /usr/lib/firmware in the Debian rootfs
#   build/firmware-initramfs/  -> extra files for the initramfs (EXTRA_FW);
#                                 build-initramfs.sh adds ADSP/CDSP/GPU itself
set -euo pipefail
cd "$(dirname "$0")/.."
FW=${1:-"/Volumes/Conasg/Firmware/OnePlus Pad 2/device-backup-2026-10-22/inventory/firmware"}
OTA=${OTA:-"/Volumes/Conasg/Firmware/OnePlus Pad 2/OPD2403EEA_16.0.5.1301(EX01)_REVERT.zip"}
WIFI_FW=${WIFI_FW:-upstream}
case $WIFI_FW in oem|hybrid|oem-mnt|hybrid-mnt|upstream) ;; *) echo "WIFI_FW: oem, hybrid, oem-mnt, hybrid-mnt or upstream" >&2; exit 1 ;; esac
OUT=build/rootfs-fw INI=build/firmware-initramfs
rm -rf "$OUT" "$INI"
mkdir -p "$OUT/qcom/sm8650" "$OUT/ath12k/WCN7850/hw2.0" "$INI"

# ADSP + CDSP (remoteproc), Adreno 750 (gen70900) microcode and zap shader
cp "$FW"/vendor_firmware_mnt/image/adsp* "$FW"/vendor_firmware_mnt/image/cdsp* "$OUT/qcom/sm8650/"
cp "$FW"/vendor_firmware/gen70900_* "$FW"/vendor_firmware/gmu_gen70900.bin "$OUT/qcom/"

# NT36532 touch firmware, as RubyLegend's driver names it. Stock loads it from the
# touch node's "firmware-data-0" property in the device tree, NOT from
# odm/firmware/tp/23926/*.img: those files are another project's (23926) and their
# firmware blanks the left half of the panel once it runs under msm
# (docs/STATUS.md, "Left half black"). Take it from the backup's live DTB.
LIVE_DTB=${LIVE_DTB:-"$(dirname "$FW")/devicetree/live.dtb"}
python3 -I - "$LIVE_DTB" "$OUT/csot-ppc100hb1-1.fw" <<'PYEOF'
import struct, subprocess, sys, re
dtb, dst = sys.argv[1], sys.argv[2]
dts = subprocess.run(["dtc", "-I", "dtb", "-O", "dts", dtb], capture_output=True, text=True).stdout
st, path = [], None
for l in dts.splitlines():
    s = l.strip(); m = re.match(r'(?:[\w,.-]+: )*([\w@,.+-]+|/) \{$', s)
    if m: st.append(m.group(1)); continue
    if s == "};": st and st.pop(); continue
    if s.startswith('compatible = "novatek,nf_nt36532"'): path = "/" + "/".join(st[1:])
assert path, "no novatek,nf_nt36532 node in " + dtb
hexs = subprocess.run(["fdtget", "-t", "bx", dtb, path, "firmware-data-0"], capture_output=True, text=True, check=True).stdout
raw = bytes(int(x, 16) for x in hexs.split())
c = (sum(raw[:-4]) + len(raw) - 5) & 0xffffffff
assert (-c) & 0xffffffff == struct.unpack("<I", raw[-4:])[0], "checksum mismatch"
open(dst, "wb").write(raw)
print(f"touch firmware: {len(raw)} bytes from {path}:firmware-data-0, checksum ok")
PYEOF
cp "$OUT/csot-ppc100hb1-1.fw" "$INI/"

# WCN7850 Wi-Fi: retain the tested HMT.1.1 baseline across fresh rebuilds.
# Experimental replacements require an explicit directory override.
PINNED_WIFI_FW=${PINNED_WIFI_FW:-inputs/firmware/ath12k/WCN7850/hw2.0}
for f in amss.bin m3.bin board-2.bin Notice.txt; do
  [ -s "$PINNED_WIFI_FW/$f" ] || { echo "missing pinned Wi-Fi input: $PINNED_WIFI_FW/$f" >&2; exit 1; }
  cp "$PINNED_WIFI_FW/$f" "$OUT/ath12k/WCN7850/hw2.0/$f"
done
# OnePlus sets (docs/HARDWARE.md §7), shadowing it from updates/. The ODM board data must
# go into a board-2.bin of its own: a board.bin is never read (tools/ath12k-board2.py).
ODM=build/stock-1301/odm-wifi
if [ ! -s "$ODM/bdwlan.elf" ] || [ ! -s "$ODM/regdb.bin" ]; then
  mkdir -p "$ODM"
  TMPO=$(mktemp -d "${TMPDIR:-/tmp}/caihong-odm.XXXXXX")
  python3 -I tools/ota_extract.py "$OTA" "$TMPO" odm >/dev/null
  docker run --rm --platform linux/arm64 -v "$TMPO/odm.img:/odm.img:ro" -v "$PWD/$ODM:/out" debian:trixie sh -ec '
    apt-get update -qq && apt-get install -y -qq --no-install-recommends erofs-utils >/dev/null 2>&1
    for f in bdwlan.elf regdb.bin; do dump.erofs --cat --path=/etc/wifi/kiwi/$f /odm.img > /out/$f; done'
  rm -rf "$TMPO"
fi
# the file skrimix ships as caihong-bdwlan.elf
echo "e2da0c1bb414781608609e6d0e76e97da16c6847  $ODM/bdwlan.elf" | shasum -c --quiet
K="$FW/vendor_firmware_mnt/image/kiwi" S="$OUT/caihong/wifi"
mkdir -p "$S/oem" "$S/hybrid"
cp "$K/amss20.bin" "$S/oem/amss.bin"          # WLAN.HMT.2.0-01788
cp "$K/phy_ucode20.elf" "$S/oem/m3.bin"
python3 -I tools/ath12k-board2.py "$ODM/bdwlan.elf" "$ODM/regdb.bin" "$S/oem/board-2.bin"
python3 -I tools/ath12k-board2.py "$ODM/bdwlan.elf" --regdb-from "$OUT/ath12k/WCN7850/hw2.0/board-2.bin" \
  "$S/hybrid/board-2.bin"
# the same with the modem partition's board data and regdb, which stock most likely loads
# (firmware_class.path searches /vendor/firmware_mnt/image first; docs/research/
# 2026-10-24-oem-wifi-txpower.md): oem-mnt and hybrid-mnt
mkdir -p "$S/oem-mnt" "$S/hybrid-mnt"
cp "$S/oem/amss.bin" "$S/oem/m3.bin" "$S/oem-mnt/"
python3 -I tools/ath12k-board2.py "$K/bdwlan.elf" "$K/regdb.bin" "$S/oem-mnt/board-2.bin"
python3 -I tools/ath12k-board2.py "$K/bdwlan.elf" --regdb-from "$OUT/ath12k/WCN7850/hw2.0/board-2.bin" \
  "$S/hybrid-mnt/board-2.bin"
echo "$WIFI_FW" > "$S/default"
rm -rf "$OUT/updates/ath12k/WCN7850/hw2.0"   # no stale set from an earlier run
if [ "$WIFI_FW" != upstream ]; then
  mkdir -p "$OUT/updates/ath12k/WCN7850/hw2.0"
  cp "$S/$WIFI_FW"/* "$OUT/updates/ath12k/WCN7850/hw2.0/"
fi
echo "wifi: '$WIFI_FW' set in updates/ath12k/WCN7850/hw2.0"

# Bluetooth (WCN7850 on UART14): the stock ROM patch and NVM files. btqca asks for
# qca/hmtbtfw20.tlv, then qca/hmtnv20.b<board id> (hmtnv20.bin for board id 0/0xffff).
mkdir -p "$OUT/qca"
cp "$FW"/vendor_bt_firmware/image/hmtbtfw20.tlv "$FW"/vendor_bt_firmware/image/hmtnv20.b* "$OUT/qca/"

# Iris video codec: the OEM-signed image (not vpu33_4v_unsigned.mbn: the PAS loader checks
# the signature). Loaded on the first open of the video device, so the rootfs is enough.
mkdir -p "$OUT/updates/qcom/vpu"
cp "$FW/vendor_firmware/vpu33_4v.mbn" "$OUT/updates/qcom/vpu/vpu33_p4.mbn"

# Camera ICP (hardware ISP, linux/patches-isp/): stock's monolithic image from
# /vendor/firmware (PAS 33 checks the signature). qcom_camera_icp requests
# qcom/sm8650/CAMERA_ICP.mbn on the first ICP boot (BPS streaming or the remoteproc
# sysfs file), so the rootfs is enough. Same file as Osilvfe's firmware/qcom/sm8650/.
# The BPS striping tables are not on the device: tools/fetch-isp-firmware.sh.
cp "$FW/vendor_firmware/CAMERA_ICP.mbn" "$OUT/qcom/sm8650/"
echo "017b854fb15f6f0889718065291f89d0e9624008906d17eed966ce6cd2d620ee  $OUT/qcom/sm8650/CAMERA_ICP.mbn" | shasum -a 256 -c --quiet

# This unit's addresses, into build/unit/ (not in git).
# Bluetooth: Android's persist.vendor.service.bdroid.bdaddr from the backup's getprop (the
# NVM files hold the placeholder 00:00:00:00:5a:ad; uefi/menu/build-linux-files.sh puts the
# address in the DT as local-bd-address).
# Wi-Fi: not in persist (no wlan_mac.bin on this unit; Android gets it from OnePlus's
# encrypted NVRAM in nonmodemst), so only from WLAN_MAC (read in Android's settings).
mkdir -p build/unit
GP="$(dirname "$FW")/system/getprop.txt"
BDA=$(sed -n 's/^\[persist\.vendor\.service\.bdroid\.bdaddr\]: \[\(.*\)\]$/\1/p' "$GP" | tr 'A-F' 'a-f')
if echo "$BDA" | grep -qE '^([0-9a-f]{2}:){5}[0-9a-f]{2}$'; then
  (umask 077; echo "$BDA" > build/unit/bt_bdaddr)
  echo "bluetooth address: build/unit/bt_bdaddr"
else
  echo "warning: no Bluetooth address in $GP" >&2
fi
if [ -n "${WLAN_MAC:-}" ]; then
  WLAN_MAC=$(echo "$WLAN_MAC" | tr 'A-F' 'a-f')
  echo "$WLAN_MAC" | grep -qE '^([0-9a-f]{2}:){5}[0-9a-f]{2}$' || { echo "bad WLAN_MAC" >&2; exit 1; }
  (umask 077; echo "$WLAN_MAC" > build/unit/wlan_mac)
fi
if [ -f build/unit/wlan_mac ]; then echo "wifi address: build/unit/wlan_mac"
else echo "note: no build/unit/wlan_mac (WLAN_MAC=...): Wi-Fi keeps the firmware's address"; fi

# Speakers (linux/audio/README.md)
tools/collect-audio-firmware.sh "$(dirname "$(dirname "$FW")")"

# the backup's files are read-only for their owner only
chmod -R u+w,go+rX "$OUT" "$INI"
du -sh "$OUT" "$INI"
