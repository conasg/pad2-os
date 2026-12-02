# System Architecture — OnePlus Pad 2 Linux (`caihong`)

This document describes the end-to-end architecture of the OnePlus Pad 2
(`caihong`, OPD2403EEA, SM8650P) mainline Linux + UEFI dual-boot port.

---

## 1. Two-Repository Layout

```
pad2-linux (mainline Linux 7.3 + caihong drivers/DTS)
    ▲ pinned by commit SHA in kernel.lock
    │
pad2-os
├── uefi/        Mu-Silicium d20 Shelf boot menu, DXE shims, host tests
├── camera/      libcamera + PipeWire SPA + hardware IFE/IPE/BPS ISP + smooth AE/AWB
├── gnome/       GNOME 48 Trixie patches (Mutter VRR, gsd-power, gnome-shell, settings)
├── apps/        caihong-camera, caihong-monitor, tablet-settings
├── cli/         caihong-boot (UKI + boot store), caihong-powerkey, caihong-sensors,
│                caihong-shell-back, caihong-crash
├── rootfs/      Debian Trixie overlay (UCM2/topology, udev, modprobe, tuned, sleep hooks)
├── scripts/     extract/ (blobs), build/ (kernel, packages, UEFI, UKI), install/
├── blobs/       Runtime OEM firmware & DXEs (extracted per device, not committed)
└── docs/        SAFETY.md, ARB.md, INSTALL.md, ARCHITECTURE.md, HARDWARE.md, TODO.md
```

---

## 2. Boot Chain & Dual-Boot Architecture

```
XBL (stock, untouched)
  └─► ABL (stock, untouched)
        ├─► Normal / reboot / Linux-restart (oplusboot.mode=modem)
        │     └─► boot_b: Android boot v4 + PAD2EFI3 + AVB (Zero-Blob Open-Source UEFI Shelf)
        │           ├── BootShim.S → SEC (stage-5 cache-enabled screen blank, preserves ABL FDT)
        │           ├── DXE (100% open-source EDK2 + SiliciumPkg; 0 proprietary Qualcomm DXEs)
        │           │     ├── FdtRamManagerLib (reads ABL FDT /memory for 8/12/16 GB RAM)
        │           │     ├── Pad2SmBiosTableLib (OnePlus Pad 2 / OPD2403 / SM8650P)
        │           │     └── UfsPassThruDxe → ScsiBusDxe → ScsiDiskDxe → DiskIoDxe → PartitionDxe → Fat
        │           └── BdsDxe / Pad2RamBoot.c (uefi/src/menu/)
        │                 ├── Open-source SM8650 UFS + apps_smmu HC (Pad2UfsHc.h, doorbell write guard)
        │                 ├── Dual-slot CRC-checked ESP boot store (BOOT0.BIN / BOOT1.BIN)
        │                 ├── Shelf UI (4 icons/page, raw SPMI volume/power keys, 5 s countdown)
        │                 ├── [Linux UKI]  → systemd-stub PE (\EFI\Linux\*.efi) → Debian 13
        │                 ├── [Linux raw]  → Pad2Sha256-verified \EFI\PAD2\LINUX\* → Debian 13
        │                 ├── [Android]    → Pad2BootAndroidNative() with saved ABL FDT + initrd
        │                 └── [Power]      → Native allow_kpoc shutdown, Reboot, or Fastboot
        │                       (all OS handoffs quiesce UFSHCI + disconnect apps_smmu SMR[106] at ExitBootServices)
        └─► Charger / alarm / crash oplusboot.mode
              └─► Quiet passthrough to Pad2BootAndroidNative() (stock handling preserved)
```

### Key Bootloader Design Properties
- **Zero proprietary DXEs & SKU-agnostic**: Boots entirely on open-source EDK2 + Project Mu with 0 Qualcomm DXEs, 0 binary shims, and 0 ADSP firmware bundle. `Pad2UfsHc.h` wakes UFS 4.0 from ABL's `UFS-PowerDown` (`0x33` → `0x11` Active via `START STOP UNIT` on `WLUN 0xD0`), configures a temporary `apps_smmu` bypass SMR for SID `0x60` (preserving Display MDSS `SMR[4]`), and enforces a hardware-level doorbell write guard. `FdtRamManagerLib` discovers DRAM from ABL's FDT so 8/12/16 GB RAM and 128/256/512 GB UFS SKUs work on any OxygenOS version.
- **No runtime NVRAM writes**: Qualcomm's `uefivarstore` is never written by UEFI or Linux. Boot entries live in two alternating 64 KiB CRC32-protected slots (`\EFI\PAD2\BOOT0.BIN` and `BOOT1.BIN`) on the ESP; a torn write automatically falls back to the previous generation.
- **No OpenSSL in BDS**: `Pad2Sha256.h` provides self-contained SHA-256 with a runtime `ID_AA64ISAR0_EL1` / `CPACR_EL1` probe for ARMv8 Crypto (`FEAT_SHA256`) and portable C fallback. Neither `OpensslPkg` nor `BaseCryptLib` is linked into `BdsDxe`.
- **Single-source C modules**: `uefi/src/` holds canonical C sources (`src/menu/`, `src/storage/`) and `uefi/mu/` holds the open-source `caihongPkg` + Mu-Silicium setup. `uefi/build.py` compiles in a single ~45 s Docker pass with only 4 minimal upstream Mu/EDK2 tweaks (top-left `GraphicsConsole.c`, `BootShim.S` marker strip, `UfsPassThruDxe` UFS 4.0 Query `DD=0` / pre-init `fDeviceInit`, and AArch64 fault register dump).
- **Flashing-free kernel updates**: `scripts/build/build-uki.sh` + `cli/caihong-boot/caihong-uki.py` + `90-caihong-uki.install` package kernel + DTB + initramfs + cmdline into standard ARM64 UKIs with atomic two-version retention on the ESP.

---

## 3. Kernel Subsystem Map (`pad2-linux`)

Branched cleanly off upstream `v7.3` with a trimmed `caihong_defconfig` (~37 MB `Image`, ~128 modules, ~25 s incremental rebuilds).

| Subsystem | Key Files | Architecture Notes |
| --- | --- | --- |
| **Device Tree** | `arch/arm64/boot/dts/qcom/sm8650-oneplus-caihong.dts` | Clean `W=1` graph/bus topology, dual-DSI panel, CSIPHY1/4 cameras, pogo UART, hall lid switch, 6× AW88261 TDM speakers, WCN7850 Wi-Fi/BT, read-only PMK8550 RTC. |
| **Display & VRR** | `drivers/gpu/drm/msm/`, `panel-novatek-nt36532.c` | Native 30/48/50/60/90/120/144 Hz seamless VFP refresh switching across dual-DSI + DSC; clean 653-line panel driver with zero debug sysfs backdoors. |
| **Touchscreen** | `drivers/input/touchscreen/novatek_nt36532_ts.c` | SPI TDDI with pre-allocated DMA-safe buffers, bounds-checked firmware upload, and panel-lifecycle IRQ tracking. |
| **Pogo Keyboard** | `drivers/input/misc/oneplus-pogo-kbd.c` | Half-duplex 921600-baud serdev driver for OPK2402 dock: keys, 5-finger MT touchpad, CapsLock LED, battery reporting, attach/detach & sleep synchronization. |
| **Thermal & Backlight** | `drivers/video/backlight/ktz8866.c`, `caihong_skin_control.c` | Native `ktz8866_set_brightness_cap()` API (no `bd->ops` monkey-patching); enforces OEM skin-temperature CPU/GPU/brightness envelopes driven by `caihong-shell-back`. |
| **Power & Battery** | `drivers/power/supply/qcom_battmgr.c`, `caihong_usb_mode_wake.c` | Oplus-gated `battmgr` reporting (writable charge limits intentionally withheld per safety rules), `s2idle` sleep/wake, USB mode wake IRQ. |
| **Audio** | `sound/soc/qcom/caihong.c`, `aw88261` | 6-speaker TDM output (2 woofers + 4 full-range) with factory RE calibration (`aw_cali.bin`) and ADSP speaker protection graph. |
| **Camera ISP** | `drivers/remoteproc/qcom_camera_icp_main.c`, `drivers/media/platform/qcom/camera-icp/qcom-camera-icp-bps.c`, `camss/`, `sc1320cs.c`, `sc820cs.c`, `gt9772.c` | Hardware CAMSS IFE + ICP remoteproc (HFI sync hardened, 400/1000 MB/s ICC BW) + V4L2 M2M BPS/IPE offload; clean `checkpatch --strict` (0 errors/warnings). |
| **Video Codec** | `drivers/media/platform/qcom/iris/` | Hardware Iris vpu33 decode (H.264/HEVC/VP9/AV1) with EOS fix (`1093`). |

---

## 4. Camera Pipeline (`camera/` + `pad2-linux`)

```
SC1320CS (13 MP + GT9772 VCM) / SC820CS (8 MP)
  └─► CAMSS CSIPHY + IFE (RAW10 capture / hardware IFE video)
        └─► V4L2 M2M qcom-camera-icp-bps (BPS stills + IPE video offload via ICP HFI)
              └─► libcamera SimplePipeline + Caihong IPA (caihong-camera_0.3-1_arm64.deb)
                    ├── Linearized center-weighted AE (Smith-predictor 30 Hz log-EV glide,
                    │   hysteresis lock, EMA lux index — no stair-stepping or pumping)
                    ├── Calibrated Planckian colour-locus AWB (enabled for both BPS & IFE,
                    │   linearized neutral RGB, damped log-gain steps, hysteresis lock)
                    ├── Continuous autofocus controller (GT9772 VCM + /etc/caihong-camera/af-profile.json)
                    └── PipeWire SPA plugin → GNOME apps / caihong-camera / browsers
```

---

## 5. Desktop & Userspace Integration (`gnome/`, `cli/`, `rootfs/`)

- **GNOME 48 Trixie patches (`gnome/`)**:
  - `mutter`: Desktop-wide native VRR refresh scaling (drops to 30/60 Hz when idle, ramps to 120/144 Hz on input/animation, matches video frame rates).
  - `gnome-settings-daemon` (`power`): Clean `s2idle` power-key and lid-switch sleep/wake without legacy initramfs overlays.
  - `gnome-shell`: Rounded display corners matching the physical panel bezel.
  - `gnome-control-center`: Generic sysfs `charge_full_design` battery capacity lookup from UPower's `native-path`.
- **Shutdown & Reboot Hooks (`rootfs/`)**:
  - `caihong-kpoc`: Writes `allow_kpoc` on Linux shutdown so plugging in a charger enters stock off-mode charging instead of unwanted boot loops.
  - `caihong-restart`: Writes restart reason `0x28` (`oplusboot.mode=modem`) on plain Linux reboot so UEFI automatically selects Linux on the next countdown.
- **Sensors (`cli/caihong-sensors`)**: Bridges ADSP accelerometer, ambient light sensor (TCS3701), and magnetometer to `iio-sensor-proxy` for 4-way auto-rotation and GNOME auto-brightness.
