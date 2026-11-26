#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Extract all required proprietary runtime & build blobs for the OnePlus Pad 2
# (caihong, OPD2403EEA) into blobs/ from your own device backup and stock OTA.
#
# Usage:
#   bash scripts/extract/extract-blobs.sh \
#     --backup /path/to/device-backup \
#     --ota /path/to/OPD2403EEA_16.0.5.1301_OTA.zip \
#     [--wlan-mac xx:xx:xx:xx:xx:xx] \
#     [--skip-uefi] [--skip-sensors]
#
# Offline device backup is produced by:
#   scripts/extract/backup_partitions.sh /path/to/device-backup
#   scripts/extract/collect_inventory.sh /path/to/device-backup/inventory
#
# Never modifies your tablet or backup directory (all reads are from read-only
# copies inside a temporary workspace).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BACKUP=""
OTA=""
WLAN_MAC="${WLAN_MAC:-}"
SKIP_UEFI=0
SKIP_SENSORS=0

while [ $# -gt 0 ]; do
  case "$1" in
    --backup) BACKUP=$2; shift 2 ;;
    --ota) OTA=$2; shift 2 ;;
    --wlan-mac) WLAN_MAC=$2; shift 2 ;;
    --skip-uefi) SKIP_UEFI=1; shift ;;
    --skip-sensors) SKIP_SENSORS=1; shift ;;
    -h|--help)
      sed -n '3,19p' "$0" | sed 's/^# \{0,1\}//'
      exit 0
      ;;
    *) echo "Unknown argument: $1" >&2; exit 1 ;;
  esac
done

[ -n "$BACKUP" ] && [ -d "$BACKUP" ] || { echo "Missing --backup DIR" >&2; exit 1; }
[ -n "$OTA" ] && [ -f "$OTA" ] || { echo "Missing --ota ZIP" >&2; exit 1; }

FW_SRC="$BACKUP/inventory/firmware"
[ -d "$FW_SRC" ] || { echo "Missing $FW_SRC (run collect_inventory.sh first)" >&2; exit 1; }

sha256_check() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum -c --quiet
  else
    shasum -a 256 -c --quiet
  fi
}

TMP=$(mktemp -d "${TMPDIR:-/tmp}/pad2-extract.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

OUT_FW="$ROOT/blobs/firmware"
OUT_SEN="$ROOT/blobs/sensors"
OUT_UEFI="$ROOT/blobs/uefi"
OUT_UNIT="$ROOT/blobs/unit"
mkdir -p "$OUT_FW/qcom/sm8650/oneplus/caihong" "$OUT_FW/qcom/caihong" \
         "$OUT_FW/ath12k/WCN7850/hw2.0" "$OUT_FW/qca" "$OUT_FW/updates/qcom/vpu" \
         "$OUT_UNIT"

echo "[extract] 1/5 ADSP, CDSP, Adreno GPU/GMU, BT, Iris VPU, Camera ICP..."
cp "$FW_SRC"/vendor_firmware_mnt/image/adsp* "$FW_SRC"/vendor_firmware_mnt/image/cdsp* "$OUT_FW/qcom/sm8650/"
cp "$FW_SRC"/vendor_firmware/gen70900_* "$FW_SRC"/vendor_firmware/gmu_gen70900.bin "$OUT_FW/qcom/"
cp "$FW_SRC"/vendor_bt_firmware/image/hmtbtfw20.tlv "$FW_SRC"/vendor_bt_firmware/image/hmtnv20.b* "$OUT_FW/qca/"
cp "$FW_SRC/vendor_firmware/vpu33_4v.mbn" "$OUT_FW/updates/qcom/vpu/vpu33_p4.mbn"
cp "$FW_SRC/vendor_firmware/CAMERA_ICP.mbn" "$OUT_FW/qcom/sm8650/"
cp "$FW_SRC/odm_firmware/aw882xx_acf.bin" "$OUT_FW/qcom/sm8650/oneplus/caihong/"

# NT36532 touch firmware from live DTB (with checksum validation)
LIVE_DTB="$BACKUP/inventory/devicetree/live.dtb"
[ -f "$LIVE_DTB" ] || { echo "Missing $LIVE_DTB" >&2; exit 1; }
python3 -I - "$LIVE_DTB" "$OUT_FW/csot-ppc100hb1-1.fw" <<'PYEOF'
import re, struct, subprocess, sys
dtb, dst = sys.argv[1], sys.argv[2]
dts = subprocess.run(["dtc", "-I", "dtb", "-O", "dts", dtb], capture_output=True, text=True, check=True).stdout
st, path = [], None
for l in dts.splitlines():
    s = l.strip()
    m = re.match(r'(?:[\w,.-]+: )*([\w@,.+-]+|/) \{$', s)
    if m: st.append(m.group(1)); continue
    if s == "};": st and st.pop(); continue
    if s.startswith('compatible = "novatek,nf_nt36532"'): path = "/" + "/".join(st[1:])
assert path, "no novatek,nf_nt36532 node in " + dtb
hexs = subprocess.run(["fdtget", "-t", "bx", dtb, path, "firmware-data-0"], capture_output=True, text=True, check=True).stdout
raw = bytes(int(x, 16) for x in hexs.split())
c = (sum(raw[:-4]) + len(raw) - 5) & 0xffffffff
assert (-c) & 0xffffffff == struct.unpack("<I", raw[-4:])[0], "touch firmware checksum mismatch"
open(dst, "wb").write(raw)
print(f"  touch firmware: {len(raw)} bytes (checksum OK)")
PYEOF

# Camera BPS striping tables (Osilvfe caihong-linux-rootfs @ 7e26d6b5cf72)
BPS_REV=7e26d6b5cf72d8459e3c3d5ee37fd19a968cedee
for r in 640x480 3264x2448 4208x3120; do
  f="bps-striping-bggr10-nv12-$r.bin"
  [ -s "$OUT_FW/qcom/sm8650/$f" ] || curl -fsSL \
    "https://raw.githubusercontent.com/Osilvfe/caihong-linux-rootfs/$BPS_REV/firmware/qcom/sm8650/$f" \
    -o "$OUT_FW/qcom/sm8650/$f"
done
(cd "$OUT_FW" && sha256_check) <<'SUMS'
017b854fb15f6f0889718065291f89d0e9624008906d17eed966ce6cd2d620ee  qcom/sm8650/CAMERA_ICP.mbn
ba1ac810e7da1c9b0f5a3699e685092ab814d8a1b96539adbea7c2c679144e5e  qcom/sm8650/bps-striping-bggr10-nv12-640x480.bin
bbb53931e0aa59260c0d088fe987be6260bfe214188f64ed8cd34c21fcce555a  qcom/sm8650/bps-striping-bggr10-nv12-3264x2448.bin
1a4181312c0c202901d1497fcb0189ea0ca2305236fd9ee0f4ec705902ee47c4  qcom/sm8650/bps-striping-bggr10-nv12-4208x3120.bin
SUMS

echo "[extract] 2/5 Audio topology + per-unit speaker calibration (persist.img)..."
PERSIST="$BACKUP/partitions/persist.img"
[ -f "$PERSIST" ] || { echo "Missing $PERSIST" >&2; exit 1; }
cp "$PERSIST" "$TMP/persist.img"
chmod 444 "$TMP/persist.img"
mkdir -p "$TMP/audio-out"
docker run --rm --platform linux/arm64 \
  -v "$ROOT/rootfs/audio/topology:/src:ro" \
  -v "$TMP/persist.img:/persist.img:ro" \
  -v "$TMP/audio-out:/out" \
  debian:trixie sh -ec '
    apt-get update -qq && apt-get install -y -qq --no-install-recommends alsa-utils e2fsprogs >/dev/null 2>&1
    cd /src && ALSA_CONFIG_TPLG=/src alsatplg -c topology.conf -o /out/OnePlus-Pad-2-tplg.bin
    debugfs -R "dump /media/aw_cali.bin /out/aw_cali.bin" /persist.img 2>/dev/null
  '
cp "$TMP/audio-out/OnePlus-Pad-2-tplg.bin" "$OUT_FW/qcom/caihong/"
python3 -I - "$TMP/audio-out/aw_cali.bin" <<'PYEOF'
import sys
d = open(sys.argv[1], "rb").read()
assert len(d) == 40, f"aw_cali.bin is {len(d)} bytes, expected 40"
re_vals = [int(d[i:i + 10].decode("ascii").strip()) for i in range(0, 40, 10)]
assert all(4000 <= r <= 30000 for r in re_vals), f"RE out of range: {re_vals}"
print("  aw_cali.bin RE (mOhm):", *re_vals)
PYEOF
install -m 600 "$TMP/audio-out/aw_cali.bin" "$OUT_UNIT/aw_cali.bin"

echo "[extract] 3/5 WCN7850 Wi-Fi (ODM board data + OEM firmware) & OTA sensor configs..."
mkdir -p "$TMP/ota" "$TMP/erofs-out"
python3 -I "$ROOT/scripts/lib/ota_extract.py" "$OTA" "$TMP/ota" odm,vendor >/dev/null
chmod 444 "$TMP/ota/odm.img" "$TMP/ota/vendor.img"
docker run --rm --platform linux/arm64 \
  -v "$TMP/ota:/in:ro" \
  -v "$TMP/persist.img:/persist.img:ro" \
  -v "$TMP/erofs-out:/out" \
  debian:trixie sh -ec '
    apt-get update -qq && apt-get install -y -qq --no-install-recommends erofs-utils e2fsprogs >/dev/null 2>&1
    mkdir -p /out/wifi /out/odm /out/vendor /out/persist
    for f in bdwlan.elf regdb.bin; do dump.erofs --cat --path=/etc/wifi/kiwi/$f /in/odm.img > /out/wifi/$f; done
    fsck.erofs --extract=/out/odm-all /in/odm.img >/dev/null 2>&1 || true
    fsck.erofs --extract=/out/vendor-all /in/vendor.img >/dev/null 2>&1 || true
    mkdir -p /out/odm/etc/sensor /out/vendor/etc
    cp -a /out/odm-all/etc/sensor/config /out/odm/etc/sensor/
    cp -a /out/vendor-all/etc/sensors /out/vendor/etc/
    rm -rf /out/odm-all /out/vendor-all
    debugfs -R "rdump /sensors /out/persist" /persist.img >/dev/null 2>&1
  '

# Wi-Fi OEM firmware (amss20.bin + phy_ucode20.elf + ODM board-2.bin)
K="$FW_SRC/vendor_firmware_mnt/image/kiwi"
cp "$K/amss20.bin" "$OUT_FW/ath12k/WCN7850/hw2.0/amss.bin"
cp "$K/phy_ucode20.elf" "$OUT_FW/ath12k/WCN7850/hw2.0/m3.bin"
python3 -I "$ROOT/scripts/lib/ath12k-board2.py" \
  "$TMP/erofs-out/wifi/bdwlan.elf" "$TMP/erofs-out/wifi/regdb.bin" \
  "$OUT_FW/ath12k/WCN7850/hw2.0/board-2.bin"

if [ "$SKIP_SENSORS" = 0 ]; then
  rm -rf "$OUT_SEN/odm" "$OUT_SEN/vendor" "$OUT_UNIT/sensors"
  mkdir -p "$OUT_SEN/odm/etc/sensor" "$OUT_SEN/vendor/etc/sensors/socinfo" "$OUT_SEN/vendor/dsp/adsp" "$OUT_UNIT/sensors"
  cp -a "$TMP/erofs-out/odm/etc/sensor/config" "$OUT_SEN/odm/etc/sensor/"
  cp -a "$TMP/erofs-out/vendor/etc/sensors/config" "$TMP/erofs-out/vendor/etc/sensors/sns_reg_config" "$OUT_SEN/vendor/etc/sensors/"
  cp "$FW_SRC/vendor_dsp/adsp/sns_tppe.so" "$OUT_SEN/vendor/dsp/adsp/"
  for f in hw_platform platform_subtype platform_subtype_id platform_version; do
    v=$(sed -n "s/^$f: //p" "$BACKUP/inventory/system/soc0.txt")
    [ -n "$v" ] || { echo "missing $f in inventory/system/soc0.txt" >&2; exit 1; }
    printf '%s\n' "$v" > "$OUT_SEN/vendor/etc/sensors/socinfo/$f"
  done
  python3 -I - "$OUT_SEN/vendor/etc/sensors/sns_reg_config" <<'PYEOF'
from pathlib import Path
import sys
p = Path(sys.argv[1])
s = p.read_text()
for f in ("hw_platform", "platform_subtype", "platform_subtype_id", "platform_version"):
    s = s.replace(f"/sys/devices/soc0/{f}\n", f"/vendor/etc/sensors/socinfo/{f}\n")
p.write_text(s)
PYEOF
  cp -a "$TMP/erofs-out/persist/sensors/registry" "$OUT_UNIT/sensors/registry"
  for f in sns_reg_version parsed_file_list.csv; do
    [ -s "$OUT_UNIT/sensors/registry/$f" ] || { echo "persist registry missing $f" >&2; exit 1; }
  done
  touch "$OUT_SEN/.gitkeep"
fi

echo "[extract] 4/5 Per-unit identity (stock boot.img, BT/WLAN MAC)..."
for cand in "$BACKUP/partitions/boot_b.img" "$BACKUP/partitions/boot_a.img"; do
  if [ -f "$cand" ]; then
    install -m 600 "$cand" "$OUT_UNIT/stock-boot.img"
    echo "  stock-boot.img copied from $(basename "$cand")"
    break
  fi
done
GP="$BACKUP/inventory/system/getprop.txt"
if [ -f "$GP" ]; then
  BDA=$(sed -n 's/^\[persist\.vendor\.service\.bdroid\.bdaddr\]: \[\(.*\)\]$/\1/p' "$GP" | tr 'A-F' 'a-f')
  if echo "$BDA" | grep -qE '^([0-9a-f]{2}:){5}[0-9a-f]{2}$'; then
    (umask 077; echo "$BDA" > "$OUT_UNIT/bt_bdaddr")
    echo "  bt_bdaddr saved to blobs/unit/bt_bdaddr"
  fi
fi
if [ -n "$WLAN_MAC" ]; then
  WLAN_MAC=$(echo "$WLAN_MAC" | tr 'A-F' 'a-f')
  echo "$WLAN_MAC" | grep -qE '^([0-9a-f]{2}:){5}[0-9a-f]{2}$' || { echo "invalid --wlan-mac" >&2; exit 1; }
  (umask 077; echo "$WLAN_MAC" > "$OUT_UNIT/wlan_mac")
  echo "  wlan_mac saved to blobs/unit/wlan_mac"
fi

if [ "$SKIP_UEFI" = 0 ]; then
  echo "[extract] 5/5 Rebasing stock UEFI DXEs from uefi partition..."
  UEFI_IMG=""
  for cand in "$BACKUP/partitions/uefi_b.img" "$BACKUP/partitions/uefi_a.img"; do
    [ -f "$cand" ] && { UEFI_IMG=$cand; break; }
  done
  [ -n "$UEFI_IMG" ] || { echo "Missing uefi_b.img / uefi_a.img in $BACKUP/partitions/" >&2; exit 1; }
  python3 -I "$ROOT/scripts/lib/fv_extract.py" "$UEFI_IMG" "$TMP/uefi-fv" >/dev/null
  git clone -q https://github.com/Axiang-dev/uefi-caihong.git "$TMP/uefi-caihong"
  git -C "$TMP/uefi-caihong" checkout -q ab99def46d0389743cc95ba2645221373768f2a7
  python3 -I "$ROOT/uefi/rebase_binaries.py" \
    "$TMP/uefi-caihong/Binaries/caihong" "$TMP/uefi-fv" "$TMP/uefi-rebased" >/dev/null
  rm -rf "$OUT_UEFI/MdeModulePkg" "$OUT_UEFI/QcomPkg" "$OUT_UEFI/RawFiles"
  cp -a "$TMP/uefi-rebased/." "$OUT_UEFI/"
  touch "$OUT_UEFI/.gitkeep"
fi

chmod -R u+w,go+rX "$OUT_FW" "$OUT_SEN" "$OUT_UEFI"
echo "[extract] Done! Blob sizes:"
du -sh "$OUT_FW" "$OUT_SEN" "$OUT_UEFI" "$ROOT/blobs/camera" "$OUT_UNIT" 2>/dev/null || true
