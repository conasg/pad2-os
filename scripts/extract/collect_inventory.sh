#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Read-only hardware inventory of the OnePlus Pad 2 running Android/LineageOS.
# Assumes adb is already root (does NOT restart adbd, so it can run alongside a backup).
set -u
OUT=${1:?usage: collect_inventory.sh OUTDIR}
mkdir -p "$OUT"/{system,kernel,devicetree,buses,display,input,power,audio,firmware,android}
sh() { adb shell "$1" </dev/null 2>&1 | tr -d '\r'; }
save() { sh "$2" > "$OUT/$1"; }

# --- system identity
save system/getprop.txt 'getprop'
save system/uname.txt 'uname -a; cat /proc/version'
save system/cmdline.txt 'cat /proc/cmdline; echo; cat /proc/bootconfig'
save system/cpuinfo.txt 'cat /proc/cpuinfo'
save system/soc0.txt 'for f in /sys/devices/soc0/*; do [ -f "$f" ] && echo "$(basename $f): $(cat $f 2>/dev/null)"; done'
save system/meminfo.txt 'cat /proc/meminfo'
save system/storage.txt 'for d in /sys/block/sd?; do echo "$(basename $d) $(cat $d/size) $(cat $d/device/model 2>/dev/null) $(cat $d/device/rev 2>/dev/null)"; done; ls -l /dev/block/by-name'
save system/slot.txt 'getprop ro.boot.slot_suffix; getprop ro.boot.verifiedbootstate; getprop ro.boot.vbmeta.device_state'

# --- kernel
save kernel/lsmod.txt 'lsmod'
save kernel/dmesg.txt 'dmesg'
save kernel/interrupts.txt 'cat /proc/interrupts'
save kernel/iomem.txt 'cat /proc/iomem'
save kernel/modules-dir.txt 'ls -l /vendor/lib/modules /vendor_dlkm/lib/modules /system_dlkm/lib/modules 2>/dev/null'
adb exec-out 'cat /proc/config.gz 2>/dev/null' > "$OUT/kernel/config.gz"
sh 'mount | grep -q " /sys/kernel/debug " || mount -t debugfs debugfs /sys/kernel/debug' >/dev/null
save kernel/regulator_summary.txt 'cat /sys/kernel/debug/regulator/regulator_summary'
save kernel/clk_summary.txt 'cat /sys/kernel/debug/clk/clk_summary'
save kernel/gpio.txt 'cat /sys/kernel/debug/gpio'
save kernel/pinctrl-pinmux.txt 'for d in /sys/kernel/debug/pinctrl/*; do echo "== $d"; cat $d/pinmux-pins 2>/dev/null; done'
save kernel/pinctrl-conf.txt 'for d in /sys/kernel/debug/pinctrl/*; do echo "== $d"; cat $d/pinconf-pins 2>/dev/null; done'
save kernel/interconnect.txt 'cat /sys/kernel/debug/interconnect/interconnect_summary'

# --- live device tree (the single most useful artefact for the port)
adb exec-out 'cat /sys/firmware/fdt' > "$OUT/devicetree/live.dtb"
save devicetree/compatible-strings.txt 'find /proc/device-tree -name compatible -exec sh -c "printf \"%s: \" \"\$1\"; tr \"\\0\" \" \" < \"\$1\"; echo" _ {} \;'
adb exec-out 'cd /proc/device-tree && tar cf - . 2>/dev/null' > "$OUT/devicetree/proc-device-tree.tar"

# --- buses and bound drivers
save buses/i2c.txt 'for d in /sys/bus/i2c/devices/*; do printf "%s name=%s modalias=%s driver=%s\n" "$(basename $d)" "$(cat $d/name 2>/dev/null)" "$(cat $d/modalias 2>/dev/null)" "$(basename $(readlink $d/driver) 2>/dev/null)"; done'
save buses/spi.txt 'for d in /sys/bus/spi/devices/*; do printf "%s modalias=%s driver=%s\n" "$(basename $d)" "$(cat $d/modalias 2>/dev/null)" "$(basename $(readlink $d/driver) 2>/dev/null)"; done'
save buses/platform-drivers.txt 'for d in /sys/bus/platform/devices/*; do printf "%s driver=%s\n" "$(basename $d)" "$(basename $(readlink $d/driver) 2>/dev/null)"; done'
save buses/usb-typec.txt 'for d in /sys/class/typec/*; do echo "== $d"; grep -r . $d 2>/dev/null | grep -v uevent | head -40; done; lsusb 2>/dev/null'
save buses/remoteprocs.txt 'for r in /sys/class/remoteproc/*; do echo "$(basename $r) name=$(cat $r/name) state=$(cat $r/state) fw=$(cat $r/firmware 2>/dev/null)"; done; ls /sys/bus/rpmsg/devices 2>/dev/null'

# --- display
save display/drm.txt 'for c in /sys/class/drm/card0-*; do echo "== $c status=$(cat $c/status 2>/dev/null)"; cat $c/modes 2>/dev/null; done'
save display/backlight.txt 'for b in /sys/class/backlight/*; do echo "== $b"; grep -r . $b 2>/dev/null | grep -vE "uevent|power/"; done'
save display/panel-dmesg.txt 'dmesg | grep -iE "panel|dsi|mdss|sde|NT365|csot|backlight" | head -400'
save display/dumpsys-display.txt 'dumpsys display'
save display/dumpsys-surfaceflinger.txt 'dumpsys SurfaceFlinger'

# --- input (touch, pen, pogo keyboard, buttons, sensors)
save input/proc-bus-input.txt 'cat /proc/bus/input/devices'
save input/touchpanel.txt 'ls -la /proc/touchpanel 2>/dev/null; for f in /proc/touchpanel/*; do [ -f $f ] && echo "== $f: $(head -c 400 $f 2>/dev/null)"; done; dmesg | grep -iE "touch|tp0|syna|goodix|focal|ilitek|himax|novatek|pen|stylus" | head -200'
save input/pogopin.txt 'for f in /proc/pogopin/*; do echo "== $f: $(cat $f 2>/dev/null)"; done'
save input/dumpsys-input.txt 'dumpsys input'
save input/sensors.txt 'dumpsys sensorservice | head -300'

# --- power, thermal, cpufreq
save power/power_supply.txt 'for p in /sys/class/power_supply/*; do echo "== $p"; cat $p/uevent; done'
save power/thermal.txt 'for z in /sys/class/thermal/thermal_zone*; do echo "$(basename $z) $(cat $z/type) $(cat $z/temp 2>/dev/null)"; done'
save power/cpufreq.txt 'for p in /sys/devices/system/cpu/cpufreq/policy*; do echo "== $p related=$(cat $p/related_cpus) gov=$(cat $p/scaling_governor)"; cat $p/scaling_available_frequencies 2>/dev/null; done'
save power/devfreq.txt 'for d in /sys/class/devfreq/*; do echo "== $d $(cat $d/name 2>/dev/null) gov=$(cat $d/governor) freqs=$(cat $d/available_frequencies 2>/dev/null)"; done'
save power/wakeup-sources.txt 'cat /sys/kernel/debug/wakeup_sources 2>/dev/null | head -200'

# --- audio
save audio/asound.txt 'cat /proc/asound/cards; echo; cat /proc/asound/pcm'
save audio/dmesg.txt 'dmesg | grep -iE "audio|snd|codec|wcd|wsa|aw88|awinic|lpass|swr|soundwire|adsp" | head -400'
mkdir -p "$OUT/audio/configs"
for f in $(sh 'ls /vendor/etc/*audio* /vendor/etc/mixer_paths* /odm/etc/*audio* /odm/etc/mixer_paths* /vendor/etc/audio/* /odm/etc/audio/* 2>/dev/null'); do
  adb pull "$f" "$OUT/audio/configs/$(echo $f | tr / _)" >/dev/null 2>&1
done

# --- connectivity
save system/wifi-bt.txt 'dmesg | grep -iE "cnss|wlan|ath1|wcn|bluetooth|btfm" | head -200; getprop | grep -iE "wlan|bluetooth|wifi"'

# --- firmware: copy every firmware directory as files (needed by mainline)
for d in /vendor/firmware /vendor/firmware_mnt /vendor/dsp /vendor/bt_firmware /odm/firmware /odm/etc/firmware; do
  if [[ $(sh "[ -d $d ] && echo yes") == yes ]]; then
    dest="$OUT/firmware/$(echo ${d#/} | tr / _)"; mkdir -p "$dest"
    adb exec-out "tar cf - -C $d . 2>/dev/null" | tar xf - -C "$dest" 2>/dev/null
  fi
done
save firmware/loaded-by-kernel.txt 'dmesg | grep -iE "firmware|\.mbn|\.mdt|\.b0[0-9]|loading|fw " | head -400'
(cd "$OUT/firmware" && find . -type f -exec shasum -a 256 {} + > SHA256SUMS)

# --- android-side dumps worth keeping
save android/camera.txt 'dumpsys media.camera'
save android/packages-vendor.txt 'pm list packages -f'
save android/vintf.txt 'cat /vendor/etc/vintf/manifest.xml /odm/etc/vintf/manifest*.xml 2>/dev/null'

echo "inventory complete: $(find "$OUT" -type f | wc -l) files, $(du -sh "$OUT" | cut -f1)"
