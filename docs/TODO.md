# OnePlus Pad 2 Linux — Roadmap & Upstream-Quality Refactoring TODO

## Engineering Bar

Every piece of code we ship — especially in `pad2-linux`, `uefi/`, `gnome/`, and
`camera/` — is held to an **upstream-review bar**: read it like a skeptical
kernel/DRM/V4L2/GNOME maintainer, reject hacks, magic numbers, layering violations,
and dead code, and refactor until it would survive real upstream code review.

---

## Phase 1 — Production Build & Packaging Pipeline (complete)

- [x] Create clean `pad2-linux` kernel repo branched off upstream `v7.3`, fold in
      `qcom_camera_icp` + `qcom-camera-icp-bps` and `caihong_skin_control`, include
      Iris EOS fix (`1093`) and native 30–144 Hz VRR (`1094–1100`), add `caihong_defconfig`,
      and verify full ARM64 LLVM build.
- [x] Create clean flattened `pad2-os` repo (`apps/`, `blobs/`, `camera/`, `cli/`,
      `docs/`, `gnome/`, `packages/`, `rootfs/`, `scripts/`, `uefi/`), curate `blobs/`
      to runtime-only files, strip `camera125` fallback from `caihong-powerkey`, and
      unify `gnome/` into `gnome/build-deb.sh`.
- [x] **Build & verify the 4 GNOME Debian Trixie `.deb` packages** (`gnome/mutter`,
      `gnome/power`, `gnome/shell`, `gnome/settings`) — proving clean application
      against Trixie sources and retiring the initramfs RAM-overlay sleep machinery.
- [x] **UEFI `d20` clean source build** (`uefi/build-d20.py`, `scripts/build/build-uefi.sh`):
      - Compiles all 6 standard EDK2 drivers (`DiskIoDxe`, `PartitionDxe`, `Fat`,
        `XhciDxe`, `UsbBusDxe`, `UsbMassStorageDxe`) directly from Mu (eliminated
        legacy `build/uefi-standard-storage-r2-20261112/` and `usb-halt-assets-r1/`).
      - Builds all 5 Qualcomm DXE shims (`GLinkDxe`, `PmicGlinkDxe` gate r6,
        `PILProxyDxe`, `VcsDxe`, `XhciPciEmulationDxe`) + integrated `UFSDxe` +
        60-file ADSP bundle from `blobs/` inside Docker (`clang-18` + `ld.lld-18`),
        removing the temporary Docker volume in `finally:`.
      - Folded the 6 `patch-*.py` string-mutation scripts into clean C modules in
        `uefi/menu/d20/`, integrated `Pad2Sha256.h` (eliminating `OpensslPkg`/
        `BaseCryptLib` from `BdsDxe`), and fixed SMBIOS `OPD2404` → `OPD2403`.
- [x] **Unify `camera/` & `rootfs/`**:
      - Moved the 21 deduplicated ISP/ANR binary profiles out of `camera/repro-base`
        into `blobs/camera/` (removed 10 MB of duplicates and dropped `camera/` from 38 MB to 4.8 MB).
      - Consolidated into one unified `caihong-camera` Debian package (`camera/build-deb.sh`,
        now `0.3-1`) with hardware IFE/IPE/BPS ISP, continuous AF, smooth linearized AE/AWB,
        `/etc/caihong-camera/af-profile.json` conffile, and `modprobe -n` runtime detection.
      - Updated `rootfs/build-rootfs.sh` + `scripts/build/build-rootfs.sh` for the
        flattened `pad2-os` layout, clean `.deb` packages, and `modprobe.d/caihong-skin.conf`
        (retired `caihong-refresh`, `caihong-lid`, `caihong-wifi-fw`, `sleep-candidate`,
        and `bind-autofocus.py`).
- [x] **Unified `scripts/extract/` & `scripts/install/`**:
      - Consolidated `collect-*.sh` + `fetch-isp-firmware.sh` + `rebase_binaries.py`
        into portable `scripts/extract/extract-blobs.sh` (zero hardcoded Mac paths)
        and made `backup_partitions.sh` / `collect_inventory.sh` macOS+Linux portable.
      - Added `scripts/build/build-all.sh` and safety-checked `scripts/install/install-packages.sh`.
- [x] **UKI / `kernel-install` updates without flashing** (`dfed2ea`):
      - Implemented `Pad2BootRemove.h`, `boot-store-tool --remove`, `scripts/build/build-uki.sh`,
        `cli/caihong-boot/caihong-uki.py` (+ host unit tests), and `90-caihong-uki.install`
        for atomic two-version UKI retention on the ESP.
- [x] **Clean `docs/`**:
      - Wrote concise `docs/INSTALL.md` and `docs/ARCHITECTURE.md`, and refreshed
        `docs/HARDWARE.md` and `docs/TODO.md`.

---

## Phase 2 — Upstream-Quality Critical Review & Refactoring

Review each subsystem **like a hostile upstream maintainer** (LKML / dri-devel /
linux-media / linux-input / linux-pm / linux-arm-msm / GNOME) and refactor every
objection until clean:

### `pad2-linux` (Kernel)
- [x] **DTS (`arch/arm64/boot/dts/qcom/sm8650-oneplus-caihong.dts`) — W=1 graph/bus audit**:
      - Removed leftover touchscreen properties (`spi-max-frequency`, `interrupts`,
        `touch-controller`) from `mdss_dsi0_panel` (eliminating `spi_bus_bridge`),
        added `#address-cells`/`#size-cells` to panel `ports`, moved `panel0_in`/`panel1_in`
        labels onto `endpoint` nodes (clearing all `graph_port`/`graph_endpoint` warnings),
        added unit address to `lost_reg_mem`, and deleted dead commented-out blocks and
        unused `oplus_secure_common` (`49fc27f1e`).
      - Remaining: full `dtbs_check` against YAML schemas and `te-gpios` ESD audit.
- [x] **Display & Native VRR (`drivers/gpu/drm/msm/`, `panel-novatek-nt36532.c`)**:
      - Replaced the 7-patch, 6-module-param `1094–1100` stack with 4 clean generic
        `drm/msm` + `panel-novatek-nt36532` commits (0 checkpatch issues).
      - Refactored `panel-novatek-nt36532.c` (1215 → 653 lines, `fad695a94`): removed
        the 320-line `manual_dcs` sysfs debug backdoor, 5 unused DSC `module_param`s,
        dead commented-out `drm_bridge` code, and `NOVA-TRACE:` `dev_info` spam.
      - Dropped `clk_ignore_unused` and `fw_devlink=permissive` (`cba0424cf`);
        verified `clk: Disabling unused clocks`, 0 deferred devices, and full
        RPMhPD + interconnect `state_synced=1`.
- [x] **Pogo Keyboard (`drivers/input/misc/oneplus-pogo-kbd.c`) (`b3271a178`)**:
      - Fixed `pogo_remove()` re-arming detect IRQ, fixed `pogo_suspend()` `sleeping`
        ordering race vs `pogo_detect_irq()`, added `smp_store_release()`/`smp_load_acquire()`
        and `READ_ONCE()`/`WRITE_ONCE()` on shared state, and cleared all `checkpatch --strict`
        code issues. (DT binding YAML still to add for upstream submission.)
- [x] **Touchscreen (`drivers/input/touchscreen/novatek_nt36532_ts.c`) (`fd732ac5f`)**:
      - Stripped ~1,000 lines of commented-out vendor code (2033 → 958 lines), pre-allocated
        DMA-safe SPI buffers, fixed firmware header/partition OOB bounds checks and
        truncated `NVT_DMA_CRC_FLAG_ADDR`, checked all upload errors, replaced `mdelay()`
        with `usleep_range()`, and tracked `irq_enabled` cleanly across panel callbacks.
- [x] **Backlight & Skin Thermal Controller (`ktz8866.c`, `caihong_skin_control.c`) (`7b7754180`)**:
      - Added native `brightness_cap` + `ktz8866_set_brightness_cap()` in `ktz8866.c`,
        eliminating `bd->ops` monkey-patching in `caihong_skin_control.c`; dropped
        `SKIN_TEST` dead code and unused `profile` param; 0 checkpatch issues.
      - Future: evaluate migrating from `caihong-shell-back` userspace input to full
        in-kernel thermal zone + cooling device integration.
- [x] **Power / Battery (`drivers/power/supply/qcom_battmgr.c`) (`0de185b8d`)**:
      - Deleted private `caihong-icl-probe.h` experiment and unused
        `POWER_SUPPLY_PROP_USB_OTG_SWITCH` (restoring unmodified `include/linux/power_supply.h`),
        autocancelled Oplus work items via `devm`, gated Oplus hooks on `oplus_fw`, and
        downgraded notification spam to `dev_dbg`.
- [x] **SoC / Audio (`caihong_usb_mode_wake.c`, `pad2_minidump.c`, `sound/soc/qcom/caihong.c`) (`8d3a6f157`, `49fc27f1e`)**:
      - Fixed `nvmem_cell_read()` length check, moved wake-IRQ teardown to `devm`,
        validated SMEM minidump TOC size + added `wmb()`, and cleared all checkpatch
        items in `sound/soc/qcom/caihong.c`.
- [x] **Camera Stack (`camss/`, `camera-icp/`, `sc1320cs.c`, `sc820cs.c`, `gt9772.c`, `camera/`)** (`e6f33d3ed`, `8c5beb395`, `61d4141`):
      - Hardened ICP HFI `send_sync()` against late-ACK races, raised memory ICC BW
        to 400/1000 MB/s, fixed `icp_video_prepare()` partial-failure handle-0 destroy,
        deleted 280-line `ipe_probe`/`ipe_output` sysfs backdoor + 5 debug `module_param`s,
        and folded `icp-post-scale.h` cleanly into `qcom_camera_icp_main.c`.
      - Fixed `qcom-camera-icp-bps.c` recovery races against `aborting`/`sleeping`,
        unified `try_fmt()`/`s_fmt()`, replaced deprecated `system_wq` with `system_dfl_wq`
        in `camss-caihong-engine.inc`, deleted dead `camss-caihong-pix.inc`, and cleared
        `checkpatch --strict` (0 errors, 0 warnings across ICP & BPS).
      - Added smooth 30 Hz linearized Smith-predictor AE and Planckian-locus AWB
        (enabled for both BPS stills & IFE video) in `caihong-camera_0.3-1_arm64.deb`
        to eliminate stepped exposure, drift, and colour pumping.
- [x] **Kernel Config (`caihong_defconfig`)** (`9d89a1591`):
      - Trimmed unused server/ACPI/CAN/L2TP/IPVS/UDF/NVDIMM/debug bloat: `Image`
        74 MB → 37 MB, `vmlinux` 657 MB → 52 MB, modules 390 → 128, incremental
        rebuilds ~25 s.

### `pad2-os` (Userspace & Firmware)
- [x] **UEFI (`uefi/menu/d20/`, `uefi/build-d20.py`)** (`b20bc19`):
      - Replaced the 6-script `patch-*.py` string-mutation chain with clean canonical
        C modules under `uefi/menu/d20/`, integrated `Pad2Sha256.h` (eliminating
        `OpensslPkg`/`BaseCryptLib` from `BdsDxe`), and fixed SMBIOS `OPD2404` → `OPD2403`.
- [x] **GNOME patches (`gnome/`)**:
      - Generalized `gnome/settings` battery capacity lookup to read `charge_full_design`
        from the device's own `native-path` under `/sys/class/power_supply/` (validated
        against path traversal) instead of hardcoding `"qcom-battmgr-bat"`, and verified
        clean Trixie `.deb` rebuild.
      - Remaining: upstream submission polish for `mutter` VRR and `gsd-power`.
- [x] **Apps & CLI (`apps/`, `cli/`, `camera/`)**:
      - Split `caihong-camera` (`0.4-1`) into a desktop/app-agnostic core runtime
        (zero GTK/GStreamer deps; works directly with GNOME Snapshot and any PipeWire
        client) plus optional `caihong-camera-app`.
      - Removed passwordless root `sudoers` rule from `caihong-monitor` so it runs
        unprivileged by default.
      - Remaining: evolve `tablet-settings` into a clean OEM-style hardware control utility.

---

## Phase 3 — Remaining Hardware & Daily-Use Features

- [x] **Live tablet qualification of Phase 2 builds** (2026-11-27):
      - RAM-booted and flashed clean `pad2-uefi-d20-avb.img` (`e065994e`, `OPD2403` SMBIOS,
        `Pad2Sha256` with zero OpenSSL in BDS, UKI Linux icon & restart auto-select) to `boot_b`.
      - Installed and booted `7.3.0-caihong-g8c5beb395546` UKI via `caihong-boot uki-install`
        (0 failed units, DMI `OnePlus Pad 2/OPD2403`).
      - Qualified `caihong-camera_0.3-3_arm64.deb` (smooth AE/AWB, indoor AE lift, fast AF)
        in standard `org.gnome.Snapshot` over PipeWire.
- [x] **Dock touchpad typing stall**: confirmed live (persists with GNOME `disable-while-typing=false`)
      that the ~0.5 s post-typing pause is built into the Smart Keyboard MCU firmware (`KA026_A_1.5.7`)
      as hardware palm rejection; added `/etc/libinput/local-overrides.quirks` (`AttrKeyboardIntegration=external`)
      so libinput does not stack a second 500 ms DWT lockout on top of it.
- [x] **Built-in microphones (WCD939x + SoundWire)** (2026-11-27):
      - Kernel (`05bfd2617`, `94c6e5497`, `aa2fdb80c`): LPASS/SoundWire/pinctrl
        system-sleep PM ops, `TX_CODEC_DMA_TX_3` capture DAI link (`<&wcd939x 1>`,
        `<&swr2 1>`, `<&lpass_txmacro 0>`), and WCD939x DT (`AMIC1`/`AMIC3`).
      - AudioReach topology (`MultiMedia2 Capture` + `TX_CODEC_DMA_TX_3`) + UCM2
        (`Internal Microphones`, 48 kHz stereo); live-verified over PipeWire with
        simultaneous speaker playback, clean `0/0` idle LPASS clock counts, and
        post-`s2idle` capture recovery.
### Daily-Use Hardware & Accessories
- [x] **Smart Keyboard Bluetooth auto-pair + `SW_TABLET_MODE`** (2026-11-29):
      - Kernel (`a000f6e0c`): `oneplus-pogo-kbd` exposes read-only `attached`,
        `bdaddr` (HCI LSB-first `%pMR`, verified `7c:6c:f0:c8:cc:f7`), and
        `firmware_version` (`KA026_A_1.5.7`) sysfs attributes + `KOBJ_CHANGE`
        uevents on attach/detach (`SW_TABLET_MODE` already wired).
      - Userspace: `cli/caihong-pogo-bt` + `90-caihong-pogo-bt.rules` caches
        `bdaddr` on attach (and disconnects BT to avoid duplicate input) and
        auto-pairs/connects on detach (ready for physical detach test; folded-behind
        detection still open pending hardware test).
- [ ] **USB-C Host / OTG dual-role switching**:
      - Cleanly switch DWC3 + UCSI between USB gadget (`device`) and USB host
        mode so flash drives, hubs, DACs, keyboards, and Ethernet adapters work
        plug-and-play without manual intervention.
- [x] **Touchscreen feel & input polish** (2026-11-30):
      - Kernel (`ff6cde579`): upgraded `novatek_nt36532_ts.c` with proper 6-byte
        slot pressure (`0..255`), `ABS_MT_TOOL_TYPE` + `MT_TOOL_PALM` palm/hold
        rejection (`0x05`/`0x06`), WDT (`0xFD`/`0xFE`) & ESD (`0x77`) auto-recovery,
        in-kernel `power_supply` charger-noise mode (`0x53`/`0x51`), and 4-orientation
        firmware edge-grip rejection (`0x79`–`0x7c`) via `edge_limit`/`charger_mode`
        sysfs attributes.
      - Userspace: `cli/caihong-speaker-rotation` syncs `edge_limit` on orientation
        changes; `gnome/mutter/patches/02-ignore-non-input-pointer-visibility.patch`
        prevents `DEVICE_ADDED`/`REMOVED`/`ENTER`/`LEAVE` events from restoring a
        hovering cursor on wake/hotplug. Live-verified all firmware ACKs, `evdev`
        capabilities, and `s2idle` resume.
- [ ] **Audio & call polish**:
      - [x] **Rotation-aware speaker L/R channel swap** (2026-11-29): `caihong.c`
        (`46539a33e`) exposes `Speaker Channel Swap Switch` backed by ADSP
        `CAIHONG_ROTATION` (`0x10013d2e`, `0` vs `2`); `cli/caihong-speaker-rotation`
        watches `iio-sensor-proxy` D-Bus (releasing accelerometer across `s2idle`).
      - [ ] USB-C analog headset support (`wcd939x` USB-SS I2C mux `@0x0e` + MBHC +
        `RX_CODEC_DMA_RX_0` headphone output / `AMIC2` headset mic).
      - [ ] Optional PipeWire echo-cancel / WebRTC noise-suppression profile for calls.
- [ ] **Battery care & PPS fast charging** *(requires explicit owner approval under `docs/SAFETY.md`)*:
      - `charge_control_end_threshold` in `qcom_battmgr` for GNOME's native
        "Preserve Battery Health" (80% limit) toggle.
      - PPS fast charging via SC8547A/SC8547 charge pumps + skin-thermal
        charge-current throttling steps.

### Standby Power, Reliability & Performance
- [x] **Deep SoC sleep (`RPMh CXSD / AOSD`) + long-sleep watchdog audit** (2026-11-30):
      - Root-caused post-UEFI `cxsd=0/ddr=0` regression (`7a40b45cc`): `framebuffer@d5100000`
        sat at DT root instead of `/chosen`, so EFI GOP's `simple-framebuffer.0` stole
        `0xd5100000` and left `d5100000.framebuffer` unbound (`-EBUSY`), permanently holding
        `state_synced = 0` on `qcom-rpmhpd` and all 4 interconnects. Moving it under
        `/chosen` (with `ranges`) restored `state_synced = 1` and **99.96% `CXSD` + `DDR` LPM**
        (`31` entries, `361.8 s` across a 6-min unplugged sleep).
      - Attached stock UFS reference clock `RPMH_LN_BB_CLK3` (`clka8`) to `&ufs_mem_phy`
        (`7a40b45cc`) and fixed `drivers/gpu/drm/msm/dsi/phy/dsi_phy.c` (`afed26d36`)
        replacing `pm_clk_add()` with explicit `clk_prepare_enable()`/`clk_disable_unprepare()`
        so `disp_cc_mdss_ahb_clk` no longer pins `bi_tcxo` (`xo.lvl`) across suspend —
        live RPMh trace confirmed `xo.lvl`, `clka8`, `cx.lvl`, `mmcx.lvl`, and `mxc.lvl`
        all drop cleanly to `0x0` at sleep entry (`aosd` still 0 from unvoted boot `clka4–7`/`11`
        or AOP policy; optional future lever alongside `clk_ignore_unused` cleanup).
      - Audited & hardened Gunyah watchdog (`d6a10cb2b`): removed stale duplicate
        `pad2_minidump_register()` from `gunyah_wdt.c`, switched to `LATE_SYSTEM_SLEEP_PM_OPS`
        (matching `qcom-wdt`), added `watchdog_stop_on_reboot()`/`unregister()`, enabled
        `CONFIG_WATCHDOG_SYSFS=y`, and verified 6+ min unplugged sleep + `watchdog0` sysfs.
- [x] **Userspace RTC offset persistence** (2026-11-29):
      - `cli/caihong-rtc-offset` + `caihong-rtc-offset.service` / `caihong-rtc-offset-save.timer`
        reads `/sys/class/rtc/rtc0/since_epoch` strictly read-only (per `docs/SAFETY.md`),
        persists the UTC delta in `/var/lib/caihong-rtc/offset`, and restores offline
        boot time cleanly before `time-sync.target`.
- [x] **Hardware video decode in browsers** (2026-11-30):
      - Wired Iris VPU33 (`/dev/video19`, V4L2 stateful M2M) across all three browser/player
        paths via `rootfs/vdec/` (strictly pinned `archive.raspberrypi.com` Trixie arm64
        allowing only FFmpeg + Chromium; everything else pinned `-1`), `cli/caihong-vdec-check`,
        and `rootfs/build-rootfs.sh` (`VDEC=1`):
        - **Firefox ESR 153**: zero-copy `h264_v4l2m2m` / `hevc_v4l2m2m` via `AV_PIX_FMT_DRM_PRIME`
          (`libavcodec61 8:7.1.5+rpt2`) + user-overridable `/etc/firefox/policies/policies.json`
          steering YouTube to H.264 on Iris; live-verified RDD holding `/dev/video19` at ~3% total CPU (1080p60).
        - **Chromium 156+rpt1**: native `V4L2StatefulVideoDecoder` on Iris for H.264 (3% CPU) and
          VP9 (1% CPU) at 1080p60 + native Wayland (`/etc/chromium.d/50-caihong-wayland`).
        - **GNOME Web (WebKitGTK 2.54) & Showtime/Totem**: native GStreamer `v4l2h264dec` /
          `v4l2h265dec` / `v4l2vp9dec` with HDR VP9/colorimetry support.
        - Iris cleanly returns to `runtime_status=suspended` after playback with 0 `dmesg` errors.
- [ ] **Performance & hardware finishing**:
      - [x] **Adreno 750 top speed-bin (903 MHz)** (2026-11-30): `c52f54670` adds
            the factory PineappleP v2 (`soc_id=577`) 903 MHz OPP (`RPMH_REGULATOR_LEVEL_TURBO`,
            `16500000` kBps, ACD `0x882a5ffd`); `caihong-{balanced,performance}` `tuned`
            profiles raised to `903000000`; live-verified `cur_freq=903000000`.
      - [x] **UFS 4.0 MCQ + WriteBooster** (2026-11-30): `11bc9354e` adds SM8650 MCQ
            MMIO (`0x01da0000`) + GIC ITS MSI (`<&gic_its 0x60>` -> 8 I/O queues + 1 poll
            queue, 8 per-CPU ESI IRQs); `685c9c5b2` fixes upstream `ufshcd_lu_init()`
            ignoring `bQueueDepth=32` in MCQ mode (`OCS=4` / `TASK_SET_FULL` -> 0 errors,
            `998 MB/s` seq write with `wb_on=1`, `82.9k` 8-thread 4K read IOPS, `s2idle` verified).
      - [x] **Rear camera dual-LED flash / torch** (2026-11-30): `c52f54670` wires both
            PM8550 channels (`led-sources = <1>, <2>`, `flash-max-microamp = <2000000>`)
            matching stock `led_flash_rear`; live-verified zero faults.
      - [ ] Panel ESD recovery (`gpio86`/`gpio43` error-flag IRQ; bogus `te-gpios`
            removed in `c52f54670`, full recovery awaits upstream DRM panel ESD hook).
      - [ ] PM8550/PM8550B BCL (brown-out current limiting) — no `qcom,bcl-v5` driver
            in mainline 7.3 yet.

### Desktop, Boot & Upstream Polish
- [x] **GNOME Shell "Restart into OxygenOS" power-menu action** (2026-11-30):
      - Added `gnome/shell/patches/02-restart-into-oxygenos.patch` (gated on
        `/usr/local/sbin/caihong-boot`, confirmation `ModalDialog` matching GNOME
        Shell 48's `end-session-dialog`, invokes `caihong-boot-restart@android.service`
        over system D-Bus via `50-caihong-boot.rules`); built, installed, and verified
        live with 0 shell warnings/errors.
- [x] **Drop bringup kernel cmdline crutches** (`uefi/menu/linux-cmdline.txt`,
      `pad2-linux` `cba0424cf`, 2026-11-30):
      - Dropped `clk_ignore_unused` and `fw_devlink=permissive` (live-verified
        `clk: Disabling unused clocks`, 0 deferred devices, 0 failed units, and all
        15 RPMhPD + interconnect `state_synced=1` after clearing stale
        `/etc/modprobe.d/caihong-isp-test.conf` so `qcom_camera_icp` binds cleanly).
      - Defaulted all 11 SM8650 camera engine/CSID/sensor parameters in-kernel
        (`camss-caihong-engine.inc`, `camss-csid-gen3.c`, `sc820cs.c`, `sc1320cs.c`)
        so they remain overridable without cluttering the cmdline.
- [x] **Pogo keyboard post-resume grace window** (`pad2-linux` `a4e1fa0a2`, 2026-11-30):
      - Extended post-resume grace to 5 s (`POGO_RESUME_GRACE_MS`) and enabled
        periodic `pogo_ping()` wake frames during attach/resume grace so a
        deep-sleeping Smart Keyboard MCU wakes cleanly without false detach.
- [x] **Bootloader (`uefi/`) Tier A structural refactor** (2026-11-30):
      - Pruned 251 historical bringup/probe files (405 → 156 files) and organized
        into `uefi/{src,shims,mu,boot,tests,docker}` + `uefi/build.py`, `uefi/README.md`,
        and `uefi/run-tests.sh` (all 14 ASan/UBSan C & Python host tests passing).
      - Verified clean `d20` rebuild matches golden `SILICIUM_UEFI.fd-bootshim` and
        `pad2-uefi-d20-avb.img` bit-for-bit.
- [x] **Bootloader (`uefi/`) Tier B — 100% open-source, zero-blob, SKU-agnostic UEFI Shelf** (2026-12-02):
      - Replaced all ~35 proprietary Qualcomm DXEs, all 6 binary shims (`uefi/shims/`),
        and the 43.3 MB ADSP bundle with 100% open-source upstream EDK2 + Project Mu
        (`Pad2UfsHc.h` + `UfsPassThruDxe` → `ScsiBusDxe` → `ScsiDiskDxe` → `DiskIoDxe`
        → `PartitionDxe` → `Fat`, `FdtRamManagerLib`, `Pad2SmBiosTableLib`).
      - Hardware-verified on live OnePlus Pad 2 via RAM-boot (`pad2-uefi-shelf-avb.img`):
        Debian 7.3 UKI (`10,634 MiB` full RAM, `OPD2403`/`SM8650P` SMBIOS, 0 failed units,
        0 deferred devices, 0 SMMU preserved mappings / faults, UFS MCQ 9 queues),
        OxygenOS native handoff, Fastboot, and cable-attached Shut down (`allow_kpoc`
        via SKU-agnostic `oplusreserve1` discovery + hardware doorbell write guard).
      - Single-pass ~45 s Docker build (`uefi/build.py`); works on any Pad 2 SKU and
        OxygenOS version given only `--stock boot.img`.
- [ ] **Cleanup & docs refresh**:
      - Evolve `tablet-settings` (retire anything GNOME Settings handles natively).
      - [x] Refresh `README.md`, `docs/SAFETY.md`, `docs/INSTALL.md`, and `docs/HARDWARE.md`
            with public-release risk disclaimers, stock-tablet dual-boot walkthrough, and
            updated assistive scripts (`extract-blobs.sh`, `gpt-linux.py`, `provision-esp.sh`).

### Deferred (no hardware available)
- [ ] **External displays (USB-C DisplayPort Alt Mode)** — no external display available to test.
- [ ] **OnePlus Stylo 2 input / wireless charging / BLE** — no stylus hardware available to test.
