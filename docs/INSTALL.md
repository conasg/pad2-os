# Installation & Build Guide — OnePlus Pad 2 (`caihong`, OPD2403EEA)

> **STOP AND READ [`SAFETY.md`](SAFETY.md) AND [`ARB.md`](ARB.md) FIRST.**
>
> Never write Qualcomm boot-chain partitions (`xbl`, `abl`, `tz`, `hyp`, `aop`,
> `uefi`, `uefivarstore`, `devinfo`, `persist`, etc.), never relock the
> bootloader, never run EDL tools, and **only use a USB 2.0 path in fastboot**.
> Every UEFI change must be RAM-booted (`fastboot boot`, max once per fresh
> boot) before any persistent `boot_b` flash.

---

## 1. Prerequisites

| Host Environment | Purpose |
| --- | --- |
| **ARM64 Linux** (e.g. OrbStack Ubuntu VM on Apple Silicon, or native ARM64 Linux) | Compiling `pad2-linux` with LLVM/Clang + `lld`, building UKIs with `ukify` + `systemd-boot-efi` |
| **Docker** (macOS or Linux, ARM64 container support) | Reproducible Debian Trixie `.deb` builds (`gnome/`, `camera/`, `cli/caihong-sensors`), trimmed initramfs assembly, and UEFI `d20` Mu-Silicium builds |
| **Platform tools** (`adb`, `fastboot`, `dtc`/`fdtput`, `python3`) | Blob extraction (once), RAM-boot verification, and SSH deployment |

Two companion repositories are used:

1. **`pad2-linux`** — Mainline Linux 7.3 kernel tree with OnePlus Pad 2 (`caihong`) drivers and DTS (pinned in `pad2-os/kernel.lock`). Must live on a **case-sensitive** filesystem (e.g. ext4 inside OrbStack Ubuntu).
2. **`pad2-os`** — This repository: UEFI `d20` boot menu, UKI tooling, GNOME 48 & camera `.deb` recipes, rootfs overlay, and host orchestration scripts.

---

## 2. Extract Device Blobs (One-Time)

Runtime firmware, Qualcomm UEFI DXEs, camera ISP/ANR profiles, and per-unit calibration files are not committed to public releases. Populate `blobs/` from your tablet (or an extracted OxygenOS 1301 payload):

```bash
# Back up critical read-only reference partitions first (optional safety step)
bash scripts/extract/backup_partitions.sh

# Populate blobs/firmware/, blobs/uefi/, blobs/camera/, blobs/sensors/, blobs/unit/
bash scripts/extract/extract-blobs.sh
```

Required files under `blobs/` (only needed for Linux userspace/firmware — **the UEFI Shelf bootloader itself requires 0 Qualcomm blobs**, only your own `stock-boot.img`):
- `blobs/firmware/qcom/sm8650/` — ADSP, CDSP, GPU, Iris VPU (`vpu33_4v.mbn`), Wi-Fi/BT firmware for Linux runtime.
- `blobs/camera/` — Deduplicated ISP/ANR profiles for `sc1320cs` / `sc820cs`.
- `blobs/unit/` — Per-unit `aw_cali.bin` (speaker calibration), `bt_bdaddr` (Bluetooth MAC), and `stock-boot.img` (any OnePlus Pad 2 SKU / OxygenOS version; pass `--stock` to `uefi/build.py`).

---

## 3. Build Everything Offline

None of the build scripts ever contact a tablet.

### 3.1 Kernel (`pad2-linux`)

Run inside your ARM64 Linux environment (e.g. OrbStack Ubuntu):

```bash
KERNEL_DIR=/home/conasg/pad2-linux bash scripts/build/build-kernel.sh
```

This verifies `pad2-linux` `HEAD` matches `kernel.lock`, builds `caihong_defconfig` with `ARCH=arm64 LLVM=1 LOCALVERSION=-caihong`, and exports `Image` (~37 MB), `sm8650-oneplus-caihong.dtb`, stripped modules (~128 `.ko`), and `SHA256SUMS` to `out/kernel/`.

### 3.2 Userspace Packages (GNOME 48, Camera, Sensors)

```bash
bash scripts/build/build-all.sh
```

Outputs ARM64 Debian Trixie `.deb` packages into `out/packages/`:
- `mutter/`, `gnome-settings-daemon/`, `gnome-shell/`, `gnome-control-center/` — Native 30–144 Hz VRR, power/ScreenShield sleep integration, panel corners, generic battery design-capacity readout.
- `camera/` — Unified `caihong-camera` (`libcamera` + PipeWire SPA + hardware IFE/IPE/BPS ISP + continuous AF + smooth hardware AE/AWB).
- `sensors/` — ADSP sensor bridge + `iio-sensor-proxy` integration.

### 3.3 Zero-Blob Open-Source UEFI Shelf Boot Image

```bash
python3 uefi/build.py --stock /path/to/stock-boot.img --force
```

Produces `out/uefi/shelf/candidate/pad2-uefi-shelf-avb.img` (Android boot v4 + compact `PAD2EFI3` payload + AVB footer):
- **0 proprietary Qualcomm DXEs, 0 binary shims, 0 ADSP firmware bundle** — works on any OnePlus Pad 2 SKU (8/12/16 GB RAM, 128/256/512 GB UFS, EEA/IN/NA/CN) and any OxygenOS version.
- Compiles open-source SM8650 UFS + `apps_smmu` (`Pad2UfsHc.h`), upstream EDK2 `UfsPassThruDxe` → `ScsiDiskDxe` → `DiskIoDxe` → `PartitionDxe` → `Fat`, `FdtRamManagerLib`, `Pad2SmBiosTableLib`, and `Pad2Sha256.h` in a single pass inside Docker (~45 s).
- Automatically cleans up its disposable Docker build volume on exit.

### 3.4 Verified Unified Kernel Image (UKI)

First assemble the trimmed initramfs and `EFI/PAD2/LINUX/` payload (uses Docker for initramfs):

```bash
KDIR=out/kernel bash uefi/boot/build-linux-files.sh out/boot/linux
```

Then build and self-verify the signed-structure ARM64 UKI (inside ARM64 Linux with `systemd-ukify` and `systemd-boot-efi` installed):

```bash
LINUX_FILES=out/boot/linux/files bash scripts/build/build-uki.sh out/boot/uki
```

This writes `out/boot/uki/pad2-debian-<release>-<sha16>.efi`, `verification.json`, and `SHA256SUMS`.

---

## 4. Safe Qualification & Deployment

### 4.1 Test a New UEFI Image in RAM First (Never Flash Untested)

Connect over a **USB 2.0 path** in fastboot mode:

```bash
fastboot boot out/uefi/shelf/candidate/pad2-uefi-shelf-avb.img
```

Verify the Shelf menu renders cleanly, volume/power navigation works, Linux boots, and Android native handoff works. Only after RAM qualification (and explicit confirmation that `boot_b` is the active dual-boot slot — never touch `boot_a` or any other partition):

```bash
# Only after RAM verification passes!
fastboot flash boot_b out/uefi/shelf/candidate/pad2-uefi-shelf-avb.img
```

> **Note (`slot-successful:b`):** Flashing `boot_b` (or running `fastboot --set-active=b`)
> resets `slot-successful:b=no` and `slot-retry-count:b=7`. Because Linux does not call
> Android's `bootctl mark-boot-successful`, every Linux-only reboot decrements the retry
> counter until the 8th boot triggers ABL's A/B fallback to slot `a`. Boot OxygenOS once
> after flashing `boot_b` so Android marks `slot-successful:b=yes` permanently.

### 4.2 Install or Update a Kernel via UKI (No Flashing Required)

Copy the built UKI `.efi` file to the running Debian tablet and install it through `caihong-boot`:

```bash
scp out/boot/uki/pad2-debian-*.efi root@172.16.42.1:/tmp/
ssh root@172.16.42.1 'caihong-boot uki-install /tmp/pad2-debian-*.efi'
```

What `caihong-boot uki-install` does automatically:
1. Validates the UKI PE/COFF sections (`.linux`, `.initrd`, `.dtb`, `.cmdline`, `.osrel`) and verifies no conflicting entry exists.
2. Mounts the read-only ESP temporarily read-write in a bounded transaction, copies the UKI to `\EFI\Linux\`, and updates the dual-slot CRC-verified boot store (`BOOT0.BIN` / `BOOT1.BIN`).
3. Sets the newly installed UKI as default while **keeping the previous working UKI** as a selectable rollback entry (two-version retention, pruning older entries via `boot-store-tool --remove`).
4. Leaves `boot_b` completely untouched.

Debian `kernel-install` updates also hook into this flow automatically via `/etc/kernel/install.d/90-caihong-uki.install`.

### 4.3 Install Userspace `.deb` Updates

```bash
# Preview packages first
bash scripts/install/install-packages.sh --host root@172.16.42.1 --dry-run

# Deploy to the tablet (verifies OnePlus Pad 2 DT compatible before installing)
bash scripts/install/install-packages.sh --host root@172.16.42.1
```

---

## 5. Rollback & Recovery

- **Kernel regression**: Hold Volume on boot to pause the UEFI Shelf countdown and select the previous UKI entry (or the fallback `EFI/PAD2/LINUX/` entry).
- **UEFI regression**: Because `fastboot boot` is RAM-only, a hard reboot reverts immediately. If `boot_b` was flashed, re-flash the last known-good `pad2-uefi-d20-avb.img` or stock `boot.img` to `boot_b` over USB 2.0 fastboot.
- **Full stock revert check**: See `scripts/install/revert-check.py` and [`SAFETY.md`](SAFETY.md).
