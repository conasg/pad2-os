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
- [ ] **DTS (`arch/arm64/boot/dts/qcom/sm8650-oneplus-caihong.dts`)**:
      - Pass `dtbs_check` against upstream DT bindings; fix wrong `te-gpios` (actually
        panel ESD error flags), drop unused template nodes, verify regulator/clock/pinctrl
        naming and ordering against upstream `sm8650-*.dts`.
- [x] **Display & Native VRR (`drivers/gpu/drm/msm/`, `panel-novatek-nt36532.c`) — VRR series refactored**:
      - Replaced the 7-patch, 6-module-param `1094–1100` stack with 4 clean
        generic `drm/msm` + `panel-novatek-nt36532` commits passing
        `checkpatch.pl --strict` with 0 errors / 0 warnings / 0 checks.
      - Remaining: review `panel-novatek-nt36532.c` against the upstream NT36532 v2
        list series (tabs, remove `NOVA-TRACE` spam); audit `clk_ignore_unused` /
        `pd_ignore_unused` / `fw_devlink=permissive` crutches.
- [ ] **Pogo Keyboard (`drivers/input/misc/oneplus-pogo-kbd.c`)**:
      - Full `linux-input` / `serdev` review: locking, lifetime/disconnect safety,
        power management (suspend/resume), standard HID/input keycodes, clean DT
        binding YAML, `checkpatch.pl --strict` clean.
- [ ] **Touchscreen (`drivers/input/touchscreen/novatek_nt36532_ts.c`)**:
      - Fix repeated input-device registration during probe deferral; clean up firmware
        loading; prepare clean `MT_TOOL_PALM` and charger-noise hooks.
- [ ] **Skin Thermal Controller (`drivers/thermal/qcom/caihong_skin_control.c`)**:
      - Critique & redesign for upstream `linux-pm`: replace ad-hoc module-param sysfs
        (`skin_input_mc`) + `backlight->ops` pointer monkey-patching with standard
        thermal framework (thermal zones + cooling devices, or proper backlight max
        brightness limit API) and evaluate folding the 7-thermistor formula from
        `caihong-shell-back` into the kernel/thermal DT.
- [ ] **Power / Battery (`drivers/power/supply/qcom_battmgr.c`)**:
      - Remove leftover one-off `caihong-icl-probe.h` experiment; fix deprecated
        workqueue & log noise; ensure clean upstreamable `qcom_battmgr` behavior.
- [ ] **Camera Stack (`camss/`, `camera-icp/`, `sc1320cs.c`, `sc820cs.c`, `gt9772.c`)**:
      - Audit for `linux-media` standards: eliminate `.inc` C-file inclusion hacks
        (`camss-caihong-*.inc`), giant hardcoded register/ANR tables where DT/firmware
        belongs, clean V4L2 subdev/PM runtime handling, proper bindings & KUnit hygiene.
- [ ] **Platform / SoC / Audio / Wi-Fi (`soc/qcom`, `sound/soc/qcom`, `ath12k`)**:
      - Audit every patch against upstream 7.3+ (drop already-upstreamed or dead
        workarounds, verify suspend/RPMh/MM1 keepalive cleanly, check `caihong.c` ASoC
        machine driver and `pad2_minidump.c`).
- [ ] **Kernel Config (`caihong_defconfig`)**:
      - Trim unused server/ACPI/CAN/L2TP/IPVS/UDF/NVDIMM/etc. bloat once our first
        clean boot passes, drop debug `CONFIG_PANIC_ON_OOPS` leftovers where appropriate,
        and keep builds fast (~1 min).

### `pad2-os` (Userspace & Firmware)
- [ ] **UEFI (`uefi/menu/`)**:
      - Replace string-patching Python layers with clean EDK2/Mu C modules; clear
        separation between platform drivers, menu UI, storage store, and USB hot-plug.
- [ ] **GNOME patches (`gnome/`)**:
      - Upstream-review all 4 patchsets (e.g. generic sysfs battery capacity lookup in
        `gnome/settings` instead of hardcoding `"qcom-battmgr-bat"`, clean upstreamable
        `mutter` VRR and `gsd-power` fixes).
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
