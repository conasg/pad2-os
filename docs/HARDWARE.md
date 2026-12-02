# Hardware and feature matrix

Current status snapshot: **November 30, 2026** — running mainline `pad2-linux`
`7.3.0-caihong` (`afed26d36`) with trimmed `caihong_defconfig`, Adreno 750 at
903 MHz, UFS 4.0 MCQ + GIC ITS ESI + WriteBooster, dual-LED rear flash, 99.96%
unplugged `CXSD` + `DDR` LPM deep sleep (`xo.lvl`/`clka8` cleanly zeroed),
hardened Gunyah watchdog, NT36532 palm rejection / 4-way edge-grip /
charger-noise mode, GNOME 48 Trixie `.deb` packages (including Mutter
hovering-pointer fix), UEFI `d20` (clean C modules, `Pad2Sha256`, `OPD2403`
SMBIOS), UKI `kernel-install` updates, WCD939x stereo built-in microphones,
rotation-aware speaker L/R swap, userspace RTC offset persistence, pogo keyboard
BT MAC/handoff, and `caihong-camera 0.4-1` (app-agnostic hardware IFE/IPE/BPS
ISP + smooth AE/AWB).

Everything the OnePlus Pad 2 (caihong, OPD2403EEA, project 23978), its accessories and
the SM8650P can do, and where the Linux port stands on each. Target: commercial quality,
which means every row should end at "works" or at "not fitted".

**Hardware availability notes:**
- **External displays (USB-C DisplayPort Alt Mode)**: deferred / untestable (owner has no external display available).
- **OnePlus Stylo 2**: deferred (owner has no stylus available).

**Status:**
- **works**
- **partial**: works with defects
- **bound**: the driver binds but the function is untested
- **broken**
- **missing**: hardware present, but no DT node or driver
- **n/f**: not fitted on this unit (a reference-design leftover in the stock DT)

**Other ports:**
- *skrimix* = `skrimix/pmaports-caihong`, branch `opd2403-bringup` (pushed 2026-10-24). It
  is far ahead of RubyLegend on several rows; review its patches before taking any (GPL;
  check each against our safety rules).
- *RubyLegend* = our vendored base (`linux/pkg/`, HEAD `293e18edd6` = what we have).

**Priority:**
- **P0**: a defect or quick win; do it now.
- **P1**: core tablet experience.
- **P2**: polish, needed for "commercial".
- **P3**: large or optional.

## 1. SoC and platform

| Block | Hardware | Linux now | Needed | Prio |
|---|---|---|---|---|
| CPUs, cpufreq | SM8650P: 1x X4 3.05 GHz, 2x A720 2.96, 3x A720 3.15, 2x A520 2.27 GHz; EPSS | works (schedutil, tuned-ppd profiles, LMh limits) | none | – |
| CPU idle | PSCI OSI, per-core and cluster states | works | try TEO (NEXT.md §4) | P2 |
| SoC low-power states | RPMh CXSD/AOSD, DDR LPM | **CXSD + DDR work (99.96%)** (2026-11-30): `/chosen/framebuffer@d5100000` + `ufs_mem_phy` `clka8` (`7a40b45cc`) and `dsi_phy` `iface` clk unprepare (`afed26d36`) sync `rpmhpd` + all 4 interconnects and zero `xo.lvl`, `clka8`, `cx.lvl`, `mmcx.lvl`, `mxc.lvl` at sleep entry (`361.8 s` CXSD/DDR across 6 min unplugged sleep; `aosd` still 0) | optional `clka4–7`/`11` & regulator sleep-set audit if chasing `aosd` | P3 |
| Suspend | s2idle (stock uses it) | **works**: local root Debian + GNOME 48 `.deb`s (`7.3.0-caihong`), Power/lid sleep & wake verified with 99.96% CXSD/DDR collapse and clean 6+ min unplugged sleep | – | – |
| Watchdog | Gunyah watchdog | **works** (2026-11-30): `d6a10cb2b` drops duplicate minidump, switches to `LATE_SYSTEM_SLEEP_PM_OPS` (disables cleanly before late sleep if active, re-arms + pings on early resume), stops on reboot/unregister, enables `CONFIG_WATCHDOG_SYSFS`; verified across 6+ min sleep | – | – |
| GPU | Adreno 750 (903 MHz max on stock) | **works** (2026-11-30): Turnip Vulkan 1.4, Freedreno GL; devfreq 231–903 MHz (`c52f54670`, factory PineappleP v2 `RPMH_REGULATOR_LEVEL_TURBO` OPP + `tuned` 903 MHz ceiling) | `vdd/vddcx` supply warnings | P3 |
| Video codec | Iris vpu33 | **works** (2026-11-30): OEM `vpu33_4v.mbn`; hardware V4L2 decode live-verified across **Firefox ESR 153** (`h264_v4l2m2m`/`hevc_v4l2m2m` zero-copy DRM PRIME, 3% CPU at 1080p60, `730 fps` FFmpeg), **Chromium 156** (V4L2 H.264 & VP9 at 1–3% CPU, native Wayland), and **GNOME Web (WebKitGTK 2.54) / Showtime** (GStreamer `v4l2h264dec`/`v4l2h265dec`/`v4l2vp9dec`); clean `runtime_status=suspended` after playback | optional GStreamer 1.28 (`v4l2av1dec`) when backported | – |
| ADSP | audio, sensors, battery, Type-C | works | – | – |
| CDSP / NPU | Hexagon NSP, fastrpc | bound | fastrpc userspace and udev permissions (optional ML offload) | P3 |
| EVA / CVP | computer-vision engine | no driver (none upstream) | none | – |
| SPSS, Gunyah VMs | secure processor, trusted VMs | not needed | none (no KVM: Gunyah owns EL2) | – |
| RNG | TRNG + SMCCC TRNG | works | – | – |
| Inline crypto | UFS ICE v4, HWKM v2 | works (raw keys) | fscrypt/LUKS inline for the install; HWKM wrapped keys optional | P2 |
| QCE crypto engine | `crypto@1dfa000` | masked | none (CPU crypto extensions are faster) | – |
| RTC | PMK8550, read-only from Linux (SAFETY rule) | **works** (2026-11-29): `caihong-rtc-offset` reads `/sys/class/rtc/rtc0/since_epoch` read-only and persists the UTC offset in `/var/lib/caihong-rtc/offset`, restoring accurate offline boot time before `time-sync.target` | – | – |
| Storage | SK hynix UFS 3.1 (`HN8T15DEHKX075`, 2 lanes, HS-G4), 6 LUNs | **works** (2026-11-30): UFS 4.0 MCQ (`11bc9354e`: 8 I/O queues + 1 poll queue, 8 GIC ITS ESI IRQs) + WriteBooster (`wb_on=1`, ~998 MB/s seq write, 82.9k 8-thread 4K read IOPS) + `bQueueDepth=32` shared-queue fix (`685c9c5b2`, 0 OCS errors, `s2idle` verified) | **never** the stock UFS firmware updater, never RPMB | – |
| microSD | **none** | disabled (patch 1059, untested) | – | – |
| RAM | 12 GB LPDDR5X | works (10.65 GB visible) | check the reserved-memory carve-outs for unused vendor regions | P3 |
| Modem, GNSS, IPA | Wi-Fi-only model | n/f | – | – |

## 2. Display

| Block | Hardware | Linux now | Needed | Prio |
|---|---|---|---|---|
| Panel | CSOT + NT36532, 3000x2120, dual DSI + DSC, 12.1" | works: 7 rates (144-30 Hz), seamless switching, caihong-refresh policy | upstream-quality panel driver (NT36532 v2 series on the list, 2026-07); hardware cursor (kept on, per owner) | – |
| Boot handover | ABL framebuffer to msm | patched, untested: 1050-1058 (skrimix 0024/0080/0082-0088; 0084, 0085, 0086 adapted). Before: dispcc RCG warning with backtrace, backlight blink, a visible blank | test on the device; then consider dropping simpledrm's 1002/1003 votes and the `*_ignore_unused` cmdline once msm holds everything | P2 |
| Backlight | KTZ8866 master + slave, 11 bit | works | – | – |
| Auto-brightness, adaptive tone | TCS3701 ALS/colour on the ADSP | missing | sensors (§5), then GNOME auto-brightness; colour temperature adaptation optional | P1 |
| Panel ESD recovery | error-flag pins gpio86 (DSI0) / gpio43 (DSI1); stock `esd-check-enabled` | bogus `te-gpios` removed (`c52f54670`); recovery handler still open | IRQ on the flags + upstream DRM panel ESD re-init path | P2 |
| CABC | panel CABC modes | missing | optional power saving (stock has it on) | P3 |
| HDR / 10-bit | panel HDR flag, ~600 nits typical / 900 HBM | missing | GNOME HDR on this LCD: low value | P3 |
| Night light, colour modes | software | works (GNOME Night Light) | colour-mode profiles optional | P3 |
| DisplayPort out | USB-C alt mode, USB3/DP combo PHY | bound, **untestable** (no external display hardware available) | WCD939x USB-SS mux in DT (SBU and orientation); deferred until external monitor available | P3 (deferred) |
| DPMS / screen off | – | works (power key wakes) | – | – |
| Touch leaves a hovering pointer | – | **fixed** (2026-11-30): `gnome/mutter/patches/02-ignore-non-input-pointer-visibility.patch` stops `update_pointer_visibility_from_event()` from flipping pointer visibility back on `DEVICE_ADDED`/`REMOVED`/`ENTER`/`LEAVE` events on wake or touchpad hotplug | – | – |

## 3. Touch and stylus

| Block | Hardware | Linux now | Needed | Prio |
|---|---|---|---|---|
| Touchscreen | NT36532 TDDI over SPI, 10 fingers, firmware from DT `firmware-data-0` | **works** (2026-11-30): fixed 6-byte high-res slot pressure (`0..255`), WDT (`0xFD`/`0xFE`) & ESD (`0x77`) auto-recovery (`ff6cde579`) | register the input device once (not per probe deferral); touch report rate: stock has no high-rate mode (`high_frame_support 0`) | – |
| Palm rejection | firmware palm flag, 4-way edge-grip limit | **works** (2026-11-30): `ABS_MT_TOOL_TYPE` + `MT_TOOL_PALM` on firmware palm/hold (`0x05`/`0x06`), 4-orientation edge-grip (`0x79`–`0x7c`) via `edge_limit` synced by `caihong-speaker-rotation` (`ff6cde579`) | – | – |
| Charger-noise mode | firmware mode while USB power is present | **works** (2026-11-30): in-kernel `power_supply` notifier sends `0x53`/`0x51` host commands (`charger_mode` sysfs, re-applied after `s2idle`/ESD, `ff6cde579`) | – | – |
| Double-tap to wake | TDDI gesture mode while the panel is off | missing | gesture mode and KEY_WAKEUP; keep TDDI rails up in suspend. Per owner: no wake on tap when the screen is fully off; maybe only when dimmed. So optional | P3 |
| Game mode, sensitivity, smoothing | firmware tables | missing | optional sysfs knobs | P3 |
| Stylus input | Stylo 2 via the NT36532: 16384 pressure, tilt ±60°, hover, 2 buttons, pen battery | **missing** | **deferred until the owner has a pen** (none to test with yet). Then: skrimix 0021 + 0075 (pen input device; fix our 1004 early return), `caihong-pen` (BlueZ agent, `pen_type`), and a 120/60/30 Hz VFP family: the pen works only with B2/B3 91/40 (skrimix 0076; stock `ro.oplus.vrr.pencil.support=1`), while our 1009 keeps every rate in the 144 Hz family. See `docs/research/2026-10-24-skrimix-review.md` | P3 (deferred) |
| Stylus charging + pairing | CPS8601 wireless TX at the top edge (i2c 0x41, firmware `wireless_pen/23978/cps8601_firmware.bin`); PM8550B boost set over pmic_glink | missing | deferred with stylus input. CPS8601 driver (skrimix 0077-0079; sends a 5.8 V hboost request over pmic_glink, owner OK needed under SAFETY rule 9); the pen sends its BLE MAC over the charging link -> auto-pair agent; pen battery as a power supply in GNOME | P3 (deferred) |
| Stylus extras | pen motor, double-tap, presentation (over BLE) | missing | BLE HID/GATT protocol unknown; investigate after pairing works | P3 |

## 4. Keyboard, cover and buttons

| Block | Hardware | Linux now | Needed | Prio |
|---|---|---|---|---|
| Power, volume keys | PMK8550 PON + RESIN, PM8550 GPIO6 | works | – | – |
| Lid / cover hall | ROHM BU52053NVX on TLMM gpio66 (stock: gpio-keys SW_LID, wake source) | **works** (patch 1059, tested with the Folio cover 2026-10-24); `caihong-lid.service` blanks the backlight and inhibits touch while closed | lid -> suspend once suspend works (logind `HandleLidSwitch=suspend`, NEXT.md §4) | P1 |
| Smart Keyboard (OPK2402) when attached | MCU on a half-duplex UART, QUP1 SE7 `a9c000`, 921600 8N1; TX gpio62, RX gpio63, TX-enable gpio14, wake gpio137, power gpio100 | **works** (2026-10-26, RAM-tested): patches 1079-1082, `oneplus-pogo-kbd` serdev driver; keys, touchpad, attach/detach cycles (owner); firmware KA026_A_1.5.7 | DT UART + serdev driver from the reverse-engineered protocol (backup `work/PROTOCOL.md`, stock driver source in `work/pogo_keyboard/`); attach detection on the RX line + heartbeat; keys including OnePlus Fn keys (0x280+) mapped to standard codes + hwdb; touchpad 5-finger MT with buttons (libinput); wake from the keyboard; screen state sent to the keyboard. Nothing in any other port | P1 |
| Keyboard CapsLock LED | via the protocol (only LED; no backlight) | **works** | LED class device | P1 |
| Keyboard battery | 205 mAh, level in the protocol | **reads** (`pogo-keyboard-battery`, 100 %) | power supply (GNOME shows it) | P2 |
| Keyboard detached (Bluetooth) | the heartbeat carries the keyboard's BT MAC (`%pMR`, verified `7c:6c:f0:c8:cc:f7`) | **integrated** (2026-11-29): `oneplus-pogo-kbd` exposes `attached`/`bdaddr`/`firmware_version` sysfs + `KOBJ_CHANGE` uevent; `caihong-pogo-bt` caches MAC on attach (disconnecting BT to avoid double input) and auto-pairs/connects on detach | physical detach test over Bluetooth | P2 |
| Keyboard NFC area | reportedly at the bottom right of the keyboard (owner, unverified); protocol NFC subcommands (0x06/0x07); the tablet's `sn-nci` node looks like a leftover | missing | low value (phone tap-to-share). Verify under Android first | P3 |
| Keyboard folded behind / tablet mode | not documented | unknown | find out whether the keyboard reports it (SW_TABLET_MODE -> GNOME on-screen keyboard) | P2 |
| Keyboard/touchpad firmware update | code exists in stock (`pogo_ota.c`), not configured on caihong | – | **do not port** (brick risk for the accessory) | – |

## 5. Sensors (all on the ADSP sensor hub)

| Block | Hardware | Linux now | Needed | Prio |
|---|---|---|---|---|
| Accelerometer + gyroscope | TDK ICM-4x607 (SSC SPI) | **accelerometer works** (2026-10-26): auto-rotate upright in all four orientations, touch follows (owner). `linux/sensors/`, DEBIAN.md "Sensors". Gyroscope not exposed (iio-sensor-proxy has no use for it) | — | P1 |
| Auto-rotation | accel | missing | the above, plus touch rotation (follows the output) and **speaker channel swap at 180/270°** (stock does) | P1 |
| Magnetometer | MEMSIC MMC56x3x | reported as a compass by iio-sensor-proxy (heading not checked) | — | P3 |
| Ambient light + RGB | ams TCS3701, one sensor; no proximity | **reads** (about 61 lux indoors, iio-sensor-proxy "Has ambient light sensor"); GNOME auto-brightness to test | — | P1 |
| Hall (cover) | BU52053NVX | see §4 lid switch (direct GPIO, no SSC needed) | – | – |
| Fusion / virtual sensors | rotation vector, step counter, etc. | missing | not needed | – |

## 6. Audio

| Block | Hardware | Linux now | Needed | Prio |
|---|---|---|---|---|
| Speakers | 6x Awinic AW88261 on TDM (2 woofers + 4 full-range), no DSP in the amps | **works** (2026-10-24): skrimix's stack (1012-1020), this unit's calibration; owner: both sides clean, volume control fine, sensible maximum; music in Firefox fine | rotation-aware channel swap with the sensors (§5) | – |
| Speaker protection | stock: ADSP speaker protection with VI feedback | integrated, untested: the stock ADSP protection graph with factory RE for amps 0-3 (none exists for 5/6: ipeak and gain floor only); -30 dB default sink volume, no hard cap | test | P1 |
| Rotation-aware channels | stock swaps channels at 180/270° | **works** (2026-11-29): `Speaker Channel Swap Switch` in `caihong.c` (`CAIHONG_ROTATION` `0x10013d2e`) driven by `caihong-speaker-rotation` over `iio-sensor-proxy` D-Bus (releasing accelerometer across `s2idle`) | – | – |
| Microphones | **2 analog mics** on the WCD939x codec (AMIC1/AMIC3); no DMICs | **works** (2026-11-27): WCD939x on `swr1`/`swr2` (`<&swr2 1>`), `TX_CODEC_DMA_TX_3` AudioReach topology, UCM2 (`Internal Microphones`, 48 kHz stereo over PipeWire), simultaneous speaker playback, `0/0` idle LPASS clocks, and `s2idle` resume verified | optional PipeWire echo-cancel / WebRTC profile for calls | – |
| Noise suppression / echo cancel | stock: ADSP Fluence | – | PipeWire echo-cancel / WebRTC for calls | P2 |
| USB-C headset (analog) | WCD939x USB-SS switch (i2c 0x0e) + MBHC; no 3.5 mm jack | missing | USB-SS mux in the DT (same node as for DP) + codec headphone path | P2 |
| USB audio | – | should work (snd-usb-audio) | test | P2 |
| DP audio | – | missing | DP dai-link | P3 |
| Bluetooth audio | WCN7850 | untested | A2DP/HFP via BlueZ/PipeWire (LDAC and aptX via userspace codecs) | P2 |
| Spatial / "Holo Audio" effects | closed stock libraries | – | EasyEffects preset tuned for the 6 speakers (optional) | P3 |

## 7. Connectivity

| Block | Hardware | Linux now | Needed | Prio |
|---|---|---|---|---|
| Wi-Fi 7 | WCN7850 on PCIe (ath12k) | **works**: NetworkManager only (WPA3), 2x2 HE 160 MHz; ath12k fixes 1030-1035 (skrimix), cold boot calibration 1062-1064 (ours); regdb fixed. **Default firmware: linux-firmware c7** (771-840 up / ~630 down at one spot). OnePlus set `oem-mnt` (HMT.2.0-01788 + modem-partition board data): 16 dBm, calibrated, 682 up / ~600 down; the ODM board data gave 4 dBm (STATUS.md 2026-10-24) | compare with the same firmware under stock Android at one spot (is ~680 its own ceiling?); real MAC (read it in Android, `WLAN_MAC=` for `collect-firmware.sh`); 6 GHz and MLO tests; SAR (research report F4) | P1 |
| Bluetooth 5.4 | WCN7850 over UART14 | partial: running on the ROM patch; address `00:00:00:00:5A:AD`. **Integrated, untested:** stock `qca/hmtbtfw20.tlv` + all `hmtnv20.b*`; BD address (stock `persist.vendor.service.bdroid.bdaddr`, `build/unit/bt_bdaddr`) put into the debug DTB as `local-bd-address`; DT alias + gpio17/18 pins (1036). Stock: gpio18 = BT/shared SW_CTRL, gpio19 = WLAN SW_CTRL (our pmu `swctrl-gpios` = 19) | test pairing and the address | P0 |
| NFC | `sn-nci` node on the tablet | n/f (probably) | see §4 keyboard NFC | – |
| FM radio, IR, fingerprint | template DT nodes | n/f | – | – |
| USB device mode | DWC3 + eUSB2 | works (USB 2 link on the Mac's port) | – | – |
| USB host / OTG, role switch | DWC3 dual-role, UCSI | bound, untested | role switching (skrimix `pad2-usb-gadget`, dwc3 fix 0055); hubs, storage, Ethernet | P1 |
| USB 3 (5 Gb/s) | QMP combo PHY | untested; **a 5 Gb/s cable crashed the bootloader** (SAFETY.md) | test only from Linux, never in fastboot | P2 |
| USB-C PD / orientation | pmic_glink UCSI | works (PD 3.0, PPS seen) | WCD939x mux (above) | – |

## 8. Power, battery, thermal

| Block | Hardware | Linux now | Needed | Prio |
|---|---|---|---|---|
| Battery reporting | battmgr gauge, 9510 mAh, 1S 4.48 V cell | works (stock-like status and %, patch 1011 v2). Integrated, untested: 1021-1028 (skrimix 0041-0045/0050/0052): writable charge thresholds removed (SAFETY rule 9), health from OEM limits, real charger type, reply validation, `shell_temp` + `shell_back` zone (`caihong-shell-back`), PPS debugfs | time estimates checked unplugged (NEXT.md §2) | – |
| Basic charging | PM8550B via ADSP | works (5 V, ~2 A from PD) | tests with a real charger once local (NEXT.md §2) | – |
| Fast charging | SC8547A + SC8547 charge pumps; SUPERVOOC 67 W (AP-driven VOOC PHY, WCD939x as D+/D- switch); PPS 55 W; UFCS 33 W; PD/QC 18 W | missing | PPS through the pumps (skrimix 0064-0066, 0081); SUPERVOOC is a large reverse-engineering job | P2 (PPS), P3 (VOOC) |
| Charge limit / battery care | stock: charge limit, smart (overnight) charging | missing | `charge_control_end_threshold` in qcom_battmgr -> GNOME "Preserve battery health"; float voltage decision (firmware 4.35 V vs stock 4.465-4.48 V, KERNEL-NOTES #5) | P1 |
| Phantom wireless supply | `qcom-battmgr-wls` (no wireless charging) | removed (patch 1060, untested) | – | – |
| Board thermistors | PMK8550 ADC5 Gen3: skin/msm, xo, wlan, PA x2, USB connector L/R, battery connector, sub-board, flash, svooc | partial: 10 channels read; 5 missing; svooc reads -15.6 °C; **no thermal zones**. Untested: 1029 adds PA x2 and the svooc pin state | the remaining channels; board zones with trips like stock (skin 60 °C, xo 78/80 °C) | P1 |
| Skin-temperature throttling | stock: `horae` + thermal tables (fast charge off at 44 °C, shutdown at 70 °C) | **works** (CPU/GPU/brightness): `caihong_skin_control` (`linux/thermal/skin-control/`) applies stock's Settings/SystemUI profile to the hottest estimated case surface, including its brightness limits (700 nits at 37 °C down to 100 nits at 49 °C; the slider keeps its value); still loads under the UEFI menu. Physical heat test 2026-11-17, 30 min full CPU+GPU load: settles at 44-46 °C (mean 45.1, peak 47.1), battery peak 38 °C | charge-current steps from the same stock profile (waits for fast charging) | P1 |
| Brown-out limits (BCL) | PM8550/PM8550B BCL | missing | BCL zones | P2 |
| PMIC temperature alarms | 7 PMICs | bound | cosmetic | – |
| Haptics | PM8550B HV haptics block | **n/f: no motor** (owner confirmed 2026-10-24; stock has no vibrator service either); the block probably only supplies the pen-charger boost | nothing to build | – |
| RGB status LED | PM8550 tri-LED | n/f (template) | – | – |

## 9. Cameras

| Block | Hardware | Linux now | Needed | Prio |
|---|---|---|---|---|
| Rear | SmartSens SC1320CS 13 MP, AF (Giantec GT9772 VCM), OTP EEPROM 0x50; CSIPHY1, CCI0 m1 | **works** (`caihong-camera 0.3-1` + `pad2-linux` `8c5beb395`): hardware CAMSS IFE + ICP/BPS/IPE offload, continuous AF, smooth 30 Hz linearized AE and Planckian-locus AWB | live tablet qualification of `0.3-1` smooth AE/AWB; refine low-light tuning | P2 |
| Front | SmartSens SC820CS 8 MP, fixed focus; CSIPHY4, CCI0 m0 | **works** (`caihong-camera 0.3-1` + `pad2-linux` `8c5beb395`): hardware CAMSS IFE + ICP/BPS/IPE offload, smooth 30 Hz linearized AE and Planckian-locus AWB | live tablet qualification of `0.3-1` smooth AE/AWB | P2 |
| Flash / torch | PM8550 flash LED, 2 sources | **works** (2026-11-30): `c52f54670` wires `led-sources = <1>, <2>` (`led-max-microamp = 500000`, `flash-max-microamp = 2000000`); live-verified torch pulse with zero faults | – | – |
| Face unlock | stock: 2D, front camera | – | none (insecure with a 2D camera; Howdy at most) | – |

## 10. Software parity (no new hardware)

| Feature | Notes | Prio |
|---|---|---|
| Install to local storage | **works**: local Debian 13 (Trixie) rootfs with GNOME 48 `.deb`s and UKI kernel updates | – |
| Boot menu polish | **works**: 100% open-source, zero-blob UEFI Shelf (`uefi/{src,mu,boot,tests}` + `uefi/build.py` — 0 proprietary Qualcomm DXEs, 0 binary shims, 0 ADSP bundle, SKU/OxygenOS-agnostic: open-source SM8650 UFS + `apps_smmu` with doorbell write guard, `FdtRamManagerLib`, `Pad2SmBiosTableLib`, `Pad2Sha256`, native `allow_kpoc` shutdown, UKI two-version updates via `caihong-boot`). See `uefi/README.md` and `docs/INSTALL.md` | – |
| Tiling multitasking (Open Canvas) | GNOME extensions or tiling | P3 |
| Phone integration | GSConnect / KDE Connect | P3 |
| On-screen keyboard and tablet mode | GNOME OSK when no keyboard is attached (needs §4 attach detection) | P1 |
| `fwupd` | masked (running image and `build-rootfs.sh`) | – |
| `docker.service` | socket-activated (running image and `build-rootfs.sh`); the running image's stale network database removed | – |
| Product kernel config & cmdline | **done**: trimmed `caihong_defconfig` (`9d89a1591`: 37 MB `Image`, 128 modules, ~25 s incremental rebuilds); dropped `clk_ignore_unused`, `fw_devlink=permissive`, and all 11 camera cmdline params (`cba0424cf`) | P2 |
| Log noise | **cleaned**: deprecated `system_wq` replaced with `system_dfl_wq`, `battmgr` notification spam downgraded to `dev_dbg`, panel `NOVA-TRACE` spam removed | – |

## 11. Prioritised TODO

**P0 (defects and quick wins)**
1. Wi-Fi: one manager (NetworkManager); remove the networkd/wpa_supplicant@ Wi-Fi path.
2. Lid switch (gpio66, SW_LID).
3. Bluetooth firmware and the real BD address (integrated, untested).
4. Disable `mmc@8804000`.
5. Hide the wireless supply.
6. Mask `fwupd`; fix `docker.service`.

**P1 (core tablet experience)**
- **Board thermal zones and skin throttling first** (owner, 2026-10-24): a fanless tablet in a
  closed cover or a bag must protect itself in the kernel, whatever userspace does.
- Speakers (skrimix's stack integrated, test it), then mics.
- Sensors: rotation and auto-brightness (skrimix).
- Pogo keyboard driver (ours; nobody has it).
- Iris firmware (shipped, untested) and hardware video decode.
- DisplayPort out: WCD939x mux.
- USB host and role switch.
- Palm rejection.
- Charge limit.
- Local install, then suspend and SoC low-power states.
- Wi-Fi OEM board data and regdb (integrated, untested); MAC from Android settings.
- On-screen keyboard and tablet mode.

**P2 (polish)**
- Keyboard battery, Bluetooth mode, tablet-mode switch.
- PPS fast charging.
- USB-C headset; BT audio; noise suppression.
- Front camera.
- Flicker-free boot: test 1050-1058.
- Panel ESD recovery.
- GPU speed-bin.
- RTC offset.
- Touch charger-noise mode.
- BCL.
- Product kernel config.
- UFS MCQ/WriteBooster.
- USB 3 test.

**P3 (large or optional)**
- SUPERVOOC.
- Rear camera.
- CABC, HDR.
- Double-tap to wake.
- Stylus (deferred until a pen is bought): input, 120 Hz VFP family, charging and auto-pair, BLE extras. skrimix 0021/0075/0076/0077-0079 + `caihong-pen`.
- Keyboard NFC.
- NPU.
- Compass.
- Tiling and phone integration.

**Owner checks:**
- Vibration motor: **none** (confirmed 2026-10-24).
- TODO: verify that the keyboard's NFC tap area is at the bottom right, and test whether a phone reacts to it under Android.
- TODO: verify that the keyboard keeps working over Bluetooth when detached.
- TODO: verify whether Android notices the keyboard folded behind the tablet (does it switch to the on-screen keyboard?).

**Strategy:** skrimix's tree covers audio, sensors, stylus, PPS, video firmware, Wi-Fi board data and
suspend. Take each piece only after reviewing it, as a patch in `linux/patches/` crediting the
author, and keep our own versions where we are ahead (refresh rates, battery status). The
pogo keyboard, lid switch, microphones and cameras are ours to write.
