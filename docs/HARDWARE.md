# Hardware and Feature Matrix

Current status snapshot: **December 2, 2026** — running mainline `pad2-linux`
`7.3.0-caihong` (`cba0424cf`) with trimmed `caihong_defconfig` (zero bringup
cmdline crutches), **100% open-source zero-blob UEFI Shelf** (`uefi/` — 0
Qualcomm DXEs, 0 shims, SKU/OxygenOS-agnostic, clean `Debian` / `Debian
(previous)` / `Android` UKI tiles), Adreno 750 at 903 MHz, UFS 4.0 MCQ + GIC ITS
ESI + WriteBooster, dual-LED rear flash, 99.96% unplugged `CXSD` + `DDR` LPM
deep sleep (`xo.lvl`/`clka8` cleanly zeroed), hardened Gunyah watchdog, NT36532
palm rejection / 4-way edge-grip / charger-noise mode, GNOME 48 Trixie `.deb`
packages (30–144 Hz VRR, hovering-pointer fix, "Restart into OxygenOS"), Iris
VPU33 hardware video decode across Firefox/Chromium/GNOME Web, WCD939x stereo
built-in microphones, rotation-aware 6-speaker L/R swap, userspace RTC offset
persistence, pogo keyboard + BT MAC handoff, and `caihong-camera 0.4-1`
(app-agnostic hardware IFE/IPE/BPS ISP + continuous AF + smooth AE/AWB).

Everything the **OnePlus Pad 2** (`caihong`, `OPD2403`, project 23978), its
accessories, and the SM8650P SoC can do, and where the Linux port stands on
each.

**Hardware availability notes:**
- **External displays (USB-C DisplayPort Alt Mode)**: deferred / untestable (no external display hardware available).
- **OnePlus Stylo 2**: deferred (no stylus hardware available).

**Status legend:**
- **works** — hardware-verified on the tablet
- **partial** — works with known limits
- **bound** — driver binds, feature untested
- **missing** — hardware present, driver/DT work still open
- **n/f** — not fitted on this device (reference-design leftover in stock DT)

---

## 1. SoC and Platform

| Block | Hardware | Status | Notes |
| --- | --- | --- | --- |
| CPUs, cpufreq | SM8650P: 1× X4 3.05 GHz, 2× A720 2.96, 3× A720 3.15, 2× A520 2.27 GHz; EPSS | **works** | `schedutil`, `tuned-ppd` profiles (`caihong-balanced/performance/powersave`), LMh limits |
| CPU idle | PSCI OSI, per-core and cluster states | **works** | — |
| SoC low-power states | RPMh `CXSD`/`AOSD`, DDR LPM | **works (99.96% CXSD+DDR)** | `/chosen/framebuffer@d5100000`, `ufs_mem_phy` `clka8`, and `dsi_phy` `iface` clk unprepare sync `rpmhpd` + all 4 interconnects (`xo.lvl`/`clka8`/`cx.lvl`/`mmcx.lvl`/`mxc.lvl` all drop cleanly to `0x0`; `aosd` remains 0) |
| Suspend | `s2idle` (matches stock) | **works** | Power-button & lid-switch sleep/wake verified across 6+ min unplugged sleep with 99.96% CXSD/DDR collapse |
| Watchdog | Gunyah watchdog | **works** | `LATE_SYSTEM_SLEEP_PM_OPS` (clean disable across sleep, early resume re-arm + ping), stops cleanly on reboot, `CONFIG_WATCHDOG_SYSFS` enabled |
| GPU | Adreno 750 (231–903 MHz) | **works** | Turnip Vulkan 1.4, Freedreno GL, PineappleP v2 903 MHz `RPMH_REGULATOR_LEVEL_TURBO` OPP |
| Video codec | Iris VPU33 (`/dev/video19`) | **works** | OEM `vpu33_p4.mbn`; V4L2 hardware decode live-verified in Firefox ESR (`h264/hevc_v4l2m2m` DRM PRIME, ~3% CPU at 1080p60), Chromium (H.264/VP9 V4L2, 1–3% CPU), and GNOME Web/Showtime (GStreamer V4L2); clean runtime suspend after playback |
| ADSP | Audio, sensors, battery, Type-C | **works** | — |
| CDSP / NPU | Hexagon NSP, `fastrpc` | **bound** | Optional ML userspace offload |
| EVA / CVP | Computer-vision engine | no upstream driver | — |
| SPSS, Gunyah VMs | Secure processor, EL2 hypervisor | not needed | No KVM (Gunyah owns EL2) |
| RNG | TRNG + SMCCC TRNG | **works** | — |
| Inline crypto | UFS ICE v4, HWKM v2 | **works** | Raw keys supported (optional `fscrypt`/LUKS) |
| QCE crypto engine | `crypto@1dfa000` | disabled | ARMv8 CPU crypto extensions are faster |
| RTC | PMK8550 (read-only per `SAFETY.md`) | **works** | `cli/caihong-rtc-offset` reads `rtc0/since_epoch` strictly read-only and persists UTC delta for accurate offline boot time |
| Storage | UFS 4.0 / 3.1 (2 lanes, 6 LUNs) | **works** | UFS 4.0 MCQ (8 I/O queues + 1 poll queue, 8 GIC ITS ESI IRQs), WriteBooster (`wb_on=1`, ~998 MB/s seq write, 82.9k 4K IOPS), `bQueueDepth=32` shared-queue fix (`0` OCS errors). `70-caihong-ufs.rules` keeps firmware LUNs read-only |
| microSD | None | **n/f** | `mmc@8804000` disabled |
| RAM | 8 / 12 / 16 GB LPDDR5X | **works** | SKU-agnostic via UEFI `FdtRamManagerLib` (e.g. `10.63 GiB` visible on 12 GB SKU after firmware carve-outs) |
| Modem, GNSS, IPA | Wi-Fi-only tablet | **n/f** | — |

---

## 2. Display

| Block | Hardware | Status | Notes |
| --- | --- | --- | --- |
| Panel | CSOT + NT36532, 3000×2120, dual DSI + DSC, 12.1" | **works** | Native 30–144 Hz VRR (7 rates) integrated cleanly in `drm/msm` + Mutter GNOME 48 |
| Boot handover | ABL / UEFI GOP framebuffer → `msm` | **works** | `/chosen/framebuffer@d5100000` clean handover; `clk_ignore_unused` and `fw_devlink=permissive` dropped (`cba0424cf`), 0 deferred devices |
| Backlight | KTZ8866 master + slave, 11-bit | **works** | Native `brightness_cap` hook for `caihong_skin_control` thermal dimming |
| Auto-brightness / ALS | ams TCS3701 via ADSP sensor hub | **works** | Exposed through `caihong-sensors` + `iio-sensor-proxy 3.9` |
| Panel ESD recovery | Error-flag pins `gpio86` / `gpio43` | **partial** | Bogus `te-gpios` removed; full DRM panel ESD recovery hook still open |
| CABC / HDR | Panel CABC / 600–900 nit LCD | **missing** | Optional |
| Night light | Software (GNOME) | **works** | — |
| DisplayPort Alt Mode | USB-C USB3/DP combo PHY | **deferred** | Untestable (no external display hardware available); needs WCD939x USB-SS mux in DT |
| DPMS / screen off | — | **works** | Power key / lid wakes cleanly |
| Hovering pointer on touch | Mutter pointer visibility | **works (fixed)** | `gnome/mutter/patches/02-ignore-non-input-pointer-visibility.patch` prevents non-input events from restoring a hovering cursor |

---

## 3. Touch and Stylus

| Block | Hardware | Status | Notes |
| --- | --- | --- | --- |
| Touchscreen | NT36532 TDDI over SPI, 10-finger | **works** | 6-byte high-res slot pressure (`0..255`), WDT (`0xFD`/`0xFE`) & ESD (`0x77`) auto-recovery |
| Palm & edge-grip rejection | NT36532 firmware palm + 4-way edge-grip | **works** | `ABS_MT_TOOL_TYPE` + `MT_TOOL_PALM` (`0x05`/`0x06`) and 4-orientation `edge_limit` (`0x79`–`0x7c`) synced by `caihong-speaker-rotation` |
| Charger-noise mode | Firmware noise filter on USB power | **works** | In-kernel `power_supply` notifier sends `0x53`/`0x51` host commands (`charger_mode` sysfs, re-applied after `s2idle`/ESD) |
| Double-tap to wake | TDDI gesture mode | **missing** | Optional |
| Stylus (OnePlus Stylo 2) | NT36532 pen + CPS8601 wireless TX + BLE | **deferred** | No stylus hardware available to test |

---

## 4. Keyboard, Cover, and Buttons

| Block | Hardware | Status | Notes |
| --- | --- | --- | --- |
| Power & volume keys | PMK8550 PON + RESIN, PM8550 GPIO6 | **works** | UEFI Shelf navigation + Linux `caihong-powerkey` / `logind` |
| Lid / cover hall sensor | ROHM BU52053NVX (`gpio66`, `SW_LID`) | **works** | Triggers `s2idle` suspend on cover close and wakes on open |
| Smart Keyboard (`OPK2402`) attached | Half-duplex UART (`QUP1 SE7`, 921600 8N1) | **works** | `oneplus-pogo-kbd` serdev driver: keys + Fn mappings, 5-finger touchpad (`local-overrides.quirks` avoids double DWT lockout), attach/detach, 5 s post-resume wake grace |
| Keyboard CapsLock LED | Protocol LED | **works** | Standard LED class device |
| Keyboard battery | 205 mAh via pogo protocol | **works** | Exposed as `pogo-keyboard-battery` power supply |
| Keyboard detached (Bluetooth) | Heartbeat carries keyboard BT MAC | **partial** | `oneplus-pogo-kbd` exposes `attached`/`bdaddr`/`firmware_version` + `SW_TABLET_MODE`; `cli/caihong-pogo-bt` automates BT disconnect on attach and pair/connect on detach (needs physical detach qualification) |
| Keyboard NFC / folded-behind mode | Protocol NFC / tablet-mode fold | **missing** | Low priority / needs hardware check |
| Keyboard OTA firmware update | Stock `pogo_ota.c` | **not ported** | Intentionally omitted (accessory brick risk) |

---

## 5. Sensors (ADSP Sensor Hub)

| Block | Hardware | Status | Notes |
| --- | --- | --- | --- |
| Accelerometer | TDK ICM-4x607 (SSC SPI) | **works** | `caihong-sensors` + `iio-sensor-proxy 3.9` |
| Auto-rotation | Accel + GNOME + touch + audio | **works** | All 4 orientations rotate display, touch, 4-way edge-grip, and speaker L/R channels |
| Ambient light sensor | ams TCS3701 | **works** | Exposed to GNOME auto-brightness via `iio-sensor-proxy` |
| Magnetometer | MEMSIC MMC56x3x | **bound** | Reported as compass by `iio-sensor-proxy` (heading calibration unchecked) |

---

## 6. Audio

| Block | Hardware | Status | Notes |
| --- | --- | --- | --- |
| Speakers | 6× Awinic AW88261 on TDM (2 woofers + 4 full-range) | **works** | AudioReach topology + UCM2 + per-unit `aw_cali.bin` factory RE calibration |
| Rotation-aware speaker L/R swap | ADSP `CAIHONG_ROTATION` (`0x10013d2e`) | **works** | `caihong-speaker-rotation` swaps L/R channels at 180°/270° and releases accelerometer across `s2idle` |
| Built-in microphones | 2× analog mics on WCD939x (`AMIC1`/`AMIC3`) | **works** | SoundWire `swr1`/`swr2` + `TX_CODEC_DMA_TX_3` (48 kHz stereo over PipeWire), simultaneous playback, `0/0` idle LPASS clocks, `s2idle` resume verified |
| Noise suppression / echo cancel | Userspace PipeWire | **missing** | Optional PipeWire WebRTC echo-cancel profile |
| USB-C analog headset | WCD939x USB-SS mux (`i2c 0x0e`) + MBHC | **missing** | Needs USB-SS mux in DT + codec headphone/headset-mic path |
| USB digital audio | `snd-usb-audio` | **bound** | Depends on USB host/OTG role switch |
| Bluetooth audio | WCN7850 via BlueZ/PipeWire | **works** | Standard A2DP/HFP via PipeWire |

---

## 7. Connectivity

| Block | Hardware | Status | Notes |
| --- | --- | --- | --- |
| Wi-Fi 7 | WCN7850 on PCIe (`ath12k`) | **works** | NetworkManager, WPA3, 2×2 HE 160 MHz, ODM `board-2.bin` + OEM firmware, per-unit MAC via `10-caihong-wlan.link`, upstream `regulatory.db` |
| Bluetooth 5.4 | WCN7850 on UART14 | **works** | OEM `qca/hmtbtfw20.tlv` + `hmtnv20.b*` + per-unit `local-bd-address` injected into DTB |
| USB device mode (gadget) | DWC3 + eUSB2 | **works** | CDC-ECM/NCM debug network (`usb0` at `172.16.42.1`) |
| USB-C host / OTG role switch | DWC3 dual-role + UCSI | **missing** | Dual-role switching between gadget and host for hubs/storage/Ethernet still open |
| USB-C PD / orientation | `pmic_glink` UCSI | **works** | PD 3.0 / PPS source capabilities reported |
| NFC / FM / IR / Fingerprint | Template DT nodes | **n/f** | Not fitted on tablet |

---

## 8. Power, Battery, and Thermal

| Block | Hardware | Status | Notes |
| --- | --- | --- | --- |
| Battery reporting | `qcom_battmgr` (9510 mAh 1S cell) | **works** | Accurate % / status / health / charger type; `gnome-control-center` patched for generic design capacity; phantom wireless supply removed |
| Standard charging | PM8550B via ADSP | **works** | USB-C PD charging verified |
| Fast charging (PPS / SUPERVOOC) | SC8547A + SC8547 charge pumps | **missing** | PPS 55 W planned (requires explicit safety review); SUPERVOOC 67 W low priority |
| Battery charge limit (80%) | `charge_control_end_threshold` | **missing** | Planned for GNOME "Preserve Battery Health" (requires explicit safety review) |
| Skin-temperature throttling | `caihong_skin_control` + `caihong-shell-back` | **works** | Enforces stock Settings/SystemUI CPU/GPU/brightness curve (30 min full load settles at ~45 °C, battery peak 38 °C) |
| Brown-out limits (BCL) | PM8550 / PM8550B BCL | **missing** | No `qcom,bcl-v5` driver upstream in 7.3 yet |
| Haptics / RGB status LED | — | **n/f** | No vibration motor or notification LED fitted on OnePlus Pad 2 |

---

## 9. Cameras

| Block | Hardware | Status | Notes |
| --- | --- | --- | --- |
| Rear camera | SmartSens SC1320CS 13 MP + Giantec GT9772 VCM AF + OTP EEPROM (`0x50`) | **works** | `caihong-camera 0.4-1` app-agnostic PipeWire runtime (works directly in GNOME Snapshot): hardware CAMSS IFE + ICP/BPS/IPE offload, continuous AF, smooth 30 Hz linearized AE and Planckian-locus AWB |
| Front camera | SmartSens SC820CS 8 MP, fixed focus | **works** | Same hardware CAMSS IFE + ICP/BPS/IPE offload and smooth AE/AWB over PipeWire |
| Rear flash / torch | PM8550 dual-LED flash (`led-sources = <1>, <2>`) | **works** | Live-verified torch pulse (`led-max-microamp = 500000`, `flash-max-microamp = 2000000`) |

---

## 10. Bootloader & Software Parity

| Feature | Status | Notes |
| --- | --- | --- |
| Dual-boot UEFI Shelf | **works** | 100% open-source, zero-blob (`uefi/build.py`): 0 Qualcomm DXEs, 0 shims, open-source SM8650 UFS + `apps_smmu` with hardware write guard, `FdtRamManagerLib`, `Pad2SmBiosTableLib`, native `allow_kpoc` off-mode charging |
| No-flash kernel updates | **works** | Verified ARM64 UKIs managed by `caihong-boot` + Debian `kernel-install` with automatic `Debian` / `Debian (previous)` rollback tiles |
| Local Debian 13 + GNOME 48 | **works** | Reproducible rootfs (`rootfs/build-rootfs.sh`), patched GNOME 48 `.deb`s, `fwupd` masked, `Restart into OxygenOS` in power menu |
| Kernel hygiene | **works** | Trimmed `caihong_defconfig` (37 MB `Image`, 128 modules), `clk_ignore_unused` / `fw_devlink=permissive` / camera cmdline params all dropped |

---

## 11. Remaining Work

Active roadmap items (USB-C OTG host role switching, USB-C analog headsets, PipeWire echo-cancel, battery care / PPS fast charging, panel ESD recovery, and `tablet-settings` polish) are tracked in [`docs/TODO.md`](TODO.md).
