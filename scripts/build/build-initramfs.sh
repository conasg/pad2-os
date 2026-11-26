#!/usr/bin/env bash
# Inside caihong-kernel-builder:
#   build-initramfs.sh /out /src [FIRMWARE_DIR [NAME]]
# /out holds modroot from build-kernel.sh; /src is this repository.
# FIRMWARE_DIR is the backup's inventory/firmware (read-only): its ADSP/CDSP
# and Adreno files go to /lib/firmware so remoteproc and pmic_glink (USB role,
# battery) can start, as postmarketOS's initramfs does.
set -euo pipefail
OUT=$1; SRC=$2; FW=${3:-}; NAME=${4:-initramfs-debug}
MODTREE=${MODTREE:-}   # optional /lib/modules/<release> tree to ship instead of our own
EXTRA_MODS=${EXTRA_MODS:-}   # optional extra module path regex, e.g. 'pci/pwrctrl|ath/ath12k'
EXTRA_FW=${EXTRA_FW:-}       # optional directory merged into /lib/firmware
INIT=${INIT:-$SRC/uefi/menu/init}   # the UEFI menu's initramfs init
EXTRA_ROOT=${EXTRA_ROOT:-}   # optional tree copied into the root (e.g. the sleep payload)
R=$(mktemp -d)
mkdir -p $R/{bin,sbin,etc,proc,sys,dev,run,tmp,var,lib}
cp /bin/busybox $R/bin/busybox
for a in $($R/bin/busybox --list); do [ "$a" = busybox ] || ln -sf busybox $R/bin/$a; done
[ -L $R/bin/busybox ] && { echo "busybox became a symlink" >&2; exit 1; }
cp "$INIT" $R/init && chmod 755 $R/init
if [ -n "$MODTREE" ]; then
  KV=$(basename "$MODTREE")
  mkdir -p $R/lib/modules && cp -a "$MODTREE" $R/lib/modules/
  # busybox modprobe cannot read zstd modules
  find $R/lib/modules -name '*.ko.zst' -exec unzstd -q --rm {} \;
  depmod -b $R $KV || true
  echo "modules: $KV ($(find $R/lib/modules -name '*.ko*' | wc -l))"
elif [ -d "$OUT/modroot/lib/modules" ]; then
  KV=$(ls $OUT/modroot/lib/modules | head -1)
  mkdir -p $R/lib/modules/$KV
  # USB peripheral + PHY + gadget modules only
  (cd $OUT/modroot/lib/modules/$KV && find . -name '*.ko*' | grep -E 'usb/(dwc3|gadget)|phy/qualcomm|usb/common|typec|libcomposite|u_ether|usb_f_' \
     | cpio -pdm --quiet $R/lib/modules/$KV) || true
  if [ -n "$EXTRA_MODS" ]; then
    # the extra modules plus everything they depend on (modules.dep)
    want=$(cd $OUT/modroot/lib/modules/$KV && grep -E "^kernel/[^:]*($EXTRA_MODS)[^:]*:" modules.dep | tr -d ':' | tr ' ' '\n' | sort -u)
    (cd $OUT/modroot/lib/modules/$KV && printf '%s\n' $want | cpio -pdm --quiet $R/lib/modules/$KV)
    echo "extra modules: $(printf '%s\n' $want | wc -l)"
  fi
  # busybox modprobe cannot read zstd modules
  find $R/lib/modules -name '*.ko.zst' -exec unzstd -q --rm {} \;
  cp $OUT/modroot/lib/modules/$KV/modules.{order,builtin,builtin.modinfo} $R/lib/modules/$KV/ 2>/dev/null || true
  depmod -b $R $KV || true
fi
if [ -n "$FW" ]; then
  mkdir -p "$R/lib/firmware/qcom/sm8650" "$R/lib/firmware/qcom/sm8650/oneplus/caihong" "$R/lib/firmware/qcom/caihong"
  if [ -d "$FW/qcom/sm8650" ]; then
    # Clean pad2-os blobs/firmware/ layout
    cp "$FW"/qcom/sm8650/adsp* "$FW"/qcom/sm8650/cdsp* "$R/lib/firmware/qcom/sm8650/"
    cp "$FW"/qcom/gen70900_* "$FW"/qcom/gmu_gen70900.bin "$R/lib/firmware/qcom/"
    [ -f "$FW/csot-ppc100hb1-1.fw" ] && cp "$FW/csot-ppc100hb1-1.fw" "$R/lib/firmware/"
    [ -f "$FW/qcom/sm8650/oneplus/caihong/aw882xx_acf.bin" ] && cp "$FW/qcom/sm8650/oneplus/caihong/aw882xx_acf.bin" "$R/lib/firmware/qcom/sm8650/oneplus/caihong/"
    [ -f "$FW/qcom/caihong/OnePlus-Pad-2-tplg.bin" ] && cp "$FW/qcom/caihong/OnePlus-Pad-2-tplg.bin" "$R/lib/firmware/qcom/caihong/"
  else
    # Legacy backup inventory/firmware layout
    cp "$FW"/vendor_firmware_mnt/image/adsp* "$FW"/vendor_firmware_mnt/image/cdsp* "$R/lib/firmware/qcom/sm8650/"
    cp "$FW"/vendor_firmware/gen70900_* "$FW"/vendor_firmware/gmu_gen70900.bin "$R/lib/firmware/qcom/"
  fi
  echo "firmware: $(du -sh "$R/lib/firmware" | cut -f1)"
fi
[ -n "$EXTRA_FW" ] && { mkdir -p $R/lib/firmware && cp -a "$EXTRA_FW"/. $R/lib/firmware/; echo "extra firmware: $(du -sh "$EXTRA_FW" | cut -f1)"; }
[ -n "$EXTRA_ROOT" ] && { cp -a "$EXTRA_ROOT"/. $R/; echo "extra root: $(ls "$EXTRA_ROOT" | tr '\n' ' ')"; }
(cd $R && find . | LC_ALL=C sort | cpio -o -H newc -R 0:0 --quiet | gzip -9n) > $OUT/$NAME.cpio.gz
ls -la $OUT/$NAME.cpio.gz
