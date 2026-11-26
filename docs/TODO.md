# OnePlus Pad 2 Linux — Roadmap & Upstream-Quality Refactoring TODO

## Engineering Bar

Every piece of code we ship — especially in `pad2-linux`, `uefi/`, `gnome/`, and
`camera/` — is held to an **upstream-review bar**: read it like a skeptical
kernel/DRM/V4L2/GNOME maintainer, reject hacks, magic numbers, layering violations,
and dead code, and refactor until it would survive real upstream code review.

---

## Phase 1 — Production Build & Packaging Pipeline (in progress)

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
      - Follow-up polish (Phase 2): fold `patch-*.py` string-mutations into clean
        C in `caihongPkg/`, integrate `Pad2Sha256.h`, and change SMBIOS `OPD2404` → `OPD2403`.
- [x] **Unify `camera/` & `rootfs/`**:
      - Moved the 21 deduplicated ISP/ANR binary profiles out of `camera/repro-base`
        into `blobs/camera/` (removed 10 MB of duplicates and dropped `camera/` from 38 MB to 4.8 MB).
      - Consolidated into one unified `caihong-camera_0.2-1_arm64.deb` (`camera/build-deb.sh`)
        with hardware IFE/IPE/BPS ISP + continuous AF, optional unit guards in
        `caihong-af-profile.h`, `/etc/caihong-camera/af-profile.json` conffile,
        and `modprobe -n` runtime detection (works on any `pad2-linux` release).
      - Updated `rootfs/build-rootfs.sh` + `scripts/build/build-rootfs.sh` for the
        flattened `pad2-os` layout, clean `.deb` packages, and `modprobe.d/caihong-skin.conf`
        (retired `caihong-refresh`, `caihong-lid`, `caihong-wifi-fw`, `sleep-candidate`,
        and `bind-autofocus.py`).
- [x] **Unified `scripts/extract/` & `scripts/install/`**:
      - Consolidated `collect-*.sh` + `fetch-isp-firmware.sh` + `rebase_binaries.py`
        into portable `scripts/extract/extract-blobs.sh` (zero hardcoded Mac paths)
        and made `backup_partitions.sh` / `collect_inventory.sh` macOS+Linux portable.
      - Added `scripts/build/build-all.sh` and safety-checked `scripts/install/install-packages.sh`.
- [ ] **UKI / `kernel-install` updates without flashing**:
      - Implement the `UEFI-KERNEL-UPDATES.md` UKI flow with two-version retention
        on the ESP so kernel updates require zero manual file juggling.
- [ ] **Clean `docs/`**:
      - Consolidate `HARDWARE.md` and write clean `INSTALL.md` + `ARCHITECTURE.md`.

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
      - Remaining: audit `clk_ignore_unused` / `pd_ignore_unused` / `fw_devlink=permissive`.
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
- [ ] **Camera Stack (`camss/`, `camera-icp/`, `sc1320cs.c`, `sc820cs.c`, `gt9772.c`)**:
      - Cleaned `sc820cs.c` video-mode coding style (`1e25b9210`, 0 errors).
      - Remaining (dedicated ISP pass after clean boot qualification): audit
        `qcom_camera_icp_main.c`, `qcom-camera-icp-bps.c`, and `camss-caihong-*.inc`.
- [ ] **Kernel Config (`caihong_defconfig`)**:
      - Trim unused server/ACPI/CAN/L2TP/IPVS/UDF/NVDIMM/etc. bloat once our first
        clean boot passes, drop debug `CONFIG_PANIC_ON_OOPS` leftovers where appropriate,
        and keep builds fast (~1 min).

### `pad2-os` (Userspace & Firmware)
- [ ] **UEFI (`uefi/menu/`)**:
      - Replace string-patching Python layers with clean EDK2/Mu C modules; clear
        separation between platform drivers, menu UI, storage store, and USB hot-plug.
- [x] **GNOME patches (`gnome/`)**:
      - Generalized `gnome/settings` battery capacity lookup to read `charge_full_design`
        from the device's own `native-path` under `/sys/class/power_supply/` (validated
        against path traversal) instead of hardcoding `"qcom-battmgr-bat"`, and verified
        clean Trixie `.deb` rebuild.
      - Remaining: upstream submission polish for `mutter` VRR and `gsd-power`.
- [ ] **Apps & CLI (`apps/`, `cli/`)**:
      - Remove root `sudoers` requirement from `caihong-monitor` (or scope read-only
        telemetry cleanly); evolve `tablet-settings` into a clean OEM-style hardware
        control utility.

---

## Phase 3 — Remaining Hardware & Daily-Use Features

- [ ] **Dock touchpad typing stall**: investigate & fix `disable-while-typing` /
      0.5 s pointer stall on the pogo keyboard dock.
- [ ] **Built-in microphones (WCD939x + SoundWire)** — DT, topology, UCM2, PipeWire
      capture (also unlocks USB-C analog headset / MBHC).
- [ ] **External displays (USB-C DisplayPort Alt Mode)** — WCD939x USB-SS / SBU mux
      in DT + extended desktop testing.
- [ ] **Fast charging (PPS via SC8547A/SC8547) + battery care** — `charge_control_end_threshold`
      in GNOME + skin-thermal charge-current steps.
- [ ] **Polish**: touch palm rejection (`MT_TOOL_PALM`), rotation-aware speaker L/R
      swap, detached BT keyboard + folded `SW_TABLET_MODE`, userspace RTC offset
      persistence, GNOME Shell "Restart into OxygenOS" power-menu action.
- [ ] **Deferred**: OnePlus Stylo 2 input/charging/BLE (waiting for pen hardware).
