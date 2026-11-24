#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The Linux DTB the UEFI menu boots (uefi/menu/build-linux-files.sh), derived from the
# kernel's sm8650-oneplus-caihong.dtb. Needs dtc's fdtput on PATH.
#   make-debug-dtb.sh IN.dtb OUT.dtb
#
# What it changes, and why (see docs/KERNEL-NOTES.md):
#  - USB: dual role, as in the kernel DT (UCSI over pmic_glink sets the role; the
#    gadget bound at boot enumerates without it). USBPERIPH=1 forces device mode
#    (the old default: no Type-C role, so no disconnect event and no runtime
#    suspend of the controller; see docs/research/2026-10-25-idle-power.md).
#  - The display stays as ABL left it (simple-framebuffer, patches 1002/1003):
#    MDSS and the display clock controller are disabled. dispcc reconfigures the
#    MDP clock ABL is scanning out with and blanks the screen (#1).
#  - KTZ8866 backlight pair disabled: it also supplies the LCD bias rails.
#  - Touch kept, without its "panel" link: patch 1004 starts it at probe.
#    NOTOUCH=1 disables it instead.
#  - Display: by default msm drives the panel (MDSS, dispcc, panel, both KTZ8866,
#    touch following the panel). SIMPLEFB=1 instead leaves the display as ABL set
#    it up (simple-framebuffer only: MDSS, dispcc and KTZ8866 disabled, touch
#    standalone without its panel link). MSM_DISPLAY=1 is still accepted.
#  - /hypervisor removed: RubyLegend's Gunyah resource-manager node is stale for
#    this firmware, and nothing injects ABL's.
#    KEEPHYP=1 keeps it.
set -euo pipefail
cp "$1" "$2"
if [ "${USBPERIPH:-0}" = 1 ]; then
  fdtput -t s "$2" /soc@0/usb@a600000 dr_mode peripheral
  fdtput -d "$2" /soc@0/usb@a600000 usb-role-switch
fi
if [ "${SIMPLEFB:-0}" = 1 ]; then
  fdtput -t s "$2" /soc@0/display-subsystem@ae00000 status disabled
  fdtput -t s "$2" /soc@0/clock-controller@af00000 status disabled
  fdtput -t s "$2" /soc@0/geniqup@ac0000/i2c@a98000/ktz8866@11 status disabled
  fdtput -t s "$2" /soc@0/geniqup@ac0000/i2c@a88000/ktz8866@11 status disabled
fi
if [ "${NOTOUCH:-0}" = 1 ]; then
  fdtput -t s "$2" /soc@0/geniqup@ac0000/spi@a90000/touch@0 status disabled
elif [ "${SIMPLEFB:-0}" = 1 ]; then
  fdtput -d "$2" /soc@0/geniqup@ac0000/spi@a90000/touch@0 panel
fi
if [ "${KEEPHYP:-0}" != 1 ]; then
  fdtput -r "$2" /hypervisor
fi
