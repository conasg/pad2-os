# Installation & Build Guide — OnePlus Pad 2 (`caihong`, `OPD2403`)

> [!CAUTION]
> **STOP AND READ [`SAFETY.md`](SAFETY.md) AND [`ARB.md`](ARB.md) FIRST.**
>
> - **No warranty, no liability**: This guide and all accompanying code are provided **"AS IS" under GPL-2.0-only**. You assume all risk of bricking, data loss, voided warranty, or anti-rollback fuse trips.
> - **Data wipe**: Unlocking a stock OnePlus bootloader and shrinking `userdata` for dual-boot **erases all Android user data**. Back up everything off the tablet before starting.
> - **Untouchable partitions**: Never write Qualcomm boot-chain partitions (`xbl`, `abl`, `tz`, `hyp`, `aop`, `uefi`, `uefivarstore`, `devinfo`, `persist`, etc.), never relock the bootloader, and never run EDL tools.
> - **USB 2.0 ONLY in fastboot**: Direct USB 3 (5 Gb/s) links crash ABL into Qualcomm dump mode (`05C6:900E`). Always connect through a **USB 2.0 hub or USB 2.0 cable** whenever the tablet is in fastboot mode.
> - **RAM-boot first (max once per fresh boot)**: Always test a new UEFI image with `fastboot boot` before flashing `boot_<slot>`, and always hard-reset before retrying after any failed `fastboot boot` (Keymaster `SET_ROT` latch — see [`SAFETY.md`](SAFETY.md)).

---

## 0. Prerequisites

### Supported Hardware

- **OnePlus Pad 2** (`caihong`, `OPD2403`, Qualcomm Snapdragon 8 Gen 3 / SM8650P).
- The **100% open-source, zero-blob UEFI Shelf bootloader (`uefi/`)** is SKU- and OxygenOS-agnostic (8/12/16 GB RAM, 128/256/512 GB UFS, EEA/IN/NA/CN) and requires only your own `stock-boot.img`.
- **Linux runtime firmware** (ADSP, CDSP, GPU, Iris VPU, Wi-Fi/BT, audio calibration, camera ICP) must be extracted from **your own tablet** and the matching stock OxygenOS OTA `.zip` (no proprietary binaries are shipped in this repository).
- **Required cable**: A **USB 2.0 hub or USB 2.0 cable** for all `fastboot` operations.

### Host Environment

| Host Requirement | Purpose |
| --- | --- |
| **ARM64 Linux** (e.g. OrbStack Ubuntu VM on Apple Silicon, or native ARM64 Linux) | Compiling `pad2-linux` with LLVM/Clang + `lld`, building UKIs with `systemd-ukify` + `systemd-boot-efi` |
| **Docker** (macOS or Linux, `linux/arm64` container support) | Reproducible Debian Trixie `.deb` builds (`gnome/`, `camera/`, `cli/caihong-sensors`), Debian rootfs assembly, FAT32 ESP image creation, and UEFI Shelf builds |
| **Platform tools** (`adb`, `fastboot`, `dtc`, `fdtput`, `python3`, `curl`) | Read-only device backup, blob extraction, RAM-boot qualification, and SSH deployment |

Clone both companion repositories (put `pad2-linux` on a **case-sensitive** filesystem such as ext4 inside your ARM64 Linux VM, and check out the commit pinned in `pad2-os/kernel.lock`):

```bash
git clone https://github.com/conasg/pad2-os.git
git clone https://github.com/conasg/pad2-linux.git
git -C pad2-linux checkout "$(cat pad2-os/kernel.lock)"
```

---

## 1. Back Up Android Data & Unlock the Bootloader

1. **Back up all personal data** off your tablet. Unlocking the bootloader performs a factory wipe.
2. In OxygenOS, enable **Developer options** (*Settings → About device → Version → tap Build number 7 times*), then enable **OEM unlocking** and **USB debugging**.
3. Connect the tablet through a **USB 2.0 hub or USB 2.0 cable** and reboot into fastboot:
   ```bash
   adb reboot bootloader
   fastboot devices
   fastboot getvar current-slot
   ```
   Note your active slot (`a` or `b` — examples below use `<slot>`).
4. Unlock the bootloader (follow the on-screen confirmation; this wipes Android data once):
   ```bash
   fastboot flashing unlock
   ```
5. Complete minimal initial Android setup, re-enable **USB debugging**, and obtain **root ADB** on Android (for example via Magisk or KernelSU on `init_boot_<slot>`) so the read-only backup scripts in Step 2 can dump your partitions and firmware files.
   - Note: Record your real Wi-Fi MAC from *Settings → About device → Status* so you can pass `--wlan-mac` in Step 2.

---

## 2. Full Read-Only Device Backup & Blob Extraction (Mandatory)

Before writing a single byte to your tablet, take a verified read-only backup of every non-`userdata`/`super` partition and all UFS partition tables (`sda`–`sdf`). Keep this backup offline permanently — it contains your rollback `boot_<slot>.img` and original `sda` GPT dumps.

```bash
# 1. Read-only partition + GPT backup (verified by on-device vs host SHA-256)
bash scripts/extract/backup_partitions.sh /path/to/pad2-backup

# 2. Read-only hardware & firmware inventory
bash scripts/extract/collect_inventory.sh /path/to/pad2-backup/inventory
```

Verify your device's current anti-rollback (ARB) index before ever considering an OTA or firmware change (see [`ARB.md`](ARB.md)):

```bash
python3 scripts/install/revert-check.py mbn-verify /path/to/pad2-backup/partitions/xbl_b.img
```

Next, populate `blobs/` offline from your backup and the stock OxygenOS full OTA `.zip` matching your tablet's installed version (never contacts the tablet):

```bash
bash scripts/extract/extract-blobs.sh \
  --backup /path/to/pad2-backup \
  --ota /path/to/stock-oxygenos-ota.zip \
  --wlan-mac aa:bb:cc:dd:ee:ff
```

This populates:
- `blobs/firmware/` — ADSP, CDSP, Adreno GPU/GMU, Iris VPU (`vpu33_p4.mbn`), Wi-Fi 7 (`ath12k`), Bluetooth (`qca`), NT36532 touch firmware, AudioReach topology, and Camera ICP + BPS striping tables.
- `blobs/sensors/` — ADSP SSC sensor configs and `soc0` identity.
- `blobs/unit/` — Per-unit `aw_cali.bin` (speaker calibration), `bt_bdaddr`, `wlan_mac`, and `stock-boot.img`.

*(Note: `blobs/` is `.gitignore`d and must never be committed or redistributed. The UEFI Shelf bootloader itself uses **0 Qualcomm blobs** — only your `stock-boot.img` wrapper.)*

---

## 3. Build Everything Offline

None of the build commands below contact a tablet.

### 3.1 Mainline Linux 7.3 Kernel (`pad2-linux`)

Run inside your ARM64 Linux environment (with `clang`, `lld`, `llvm`, `bc`, `flex`, `bison`, `libssl-dev`):

```bash
KERNEL_DIR=/path/to/pad2-linux bash scripts/build/build-kernel.sh
```

Verifies `pad2-linux` `HEAD` matches `kernel.lock`, builds `caihong_defconfig` with `ARCH=arm64 LLVM=1 LOCALVERSION=-caihong`, and outputs `Image`, `sm8650-oneplus-caihong.dtb`, stripped modules (`modroot/`), and `SHA256SUMS` to `out/kernel/`.

### 3.2 Userspace Packages (GNOME 48, Camera, Sensors)

```bash
bash scripts/build/build-all.sh
```

Builds ARM64 Debian Trixie `.deb` packages into `out/packages/`:
- `mutter/`, `gnome-settings-daemon/`, `gnome-shell/`, `gnome-control-center/`
- `camera/` (`caihong-camera` hardware ISP/AF/AE/AWB + PipeWire runtime)
- `sensors/` (ADSP sensor hub + `iio-sensor-proxy 3.9`)

### 3.3 Debian 13 (Trixie) Root Filesystem Image

```bash
SSH_PUBKEY=~/.ssh/id_ed25519.pub bash scripts/build/build-rootfs.sh
```

Builds `out/rootfs/rootfs.img` (ext4 labeled `caihong-root`, default 10 GiB — expanded automatically after writing to your `linux` partition). Includes GNOME 48, hardware video decode (`VDEC=1`), `70-caihong-ufs.rules` read-only UFS guards, `caihong-boot`, `boot-store-tool`, read-only `/boot` automount, and `fwupd` masked.

### 3.4 Zero-Blob Open-Source UEFI Shelf Boot Image

```bash
python3 uefi/build.py --stock blobs/unit/stock-boot.img --force
```

Produces `out/uefi/shelf/candidate/pad2-uefi-shelf-avb.img` (~45 s single-pass Docker build):
- **0 proprietary Qualcomm DXEs, 0 binary shims, 0 ADSP firmware bundle**.
- Open-source SM8650 UFS 4.0 + `apps_smmu` with hardware doorbell write guard (`Pad2UfsHc.h`), `ScsiDiskDxe` born read-only, `FdtRamManagerLib` (any RAM SKU), `Pad2SmBiosTableLib`, and `Pad2Sha256.h`.

### 3.5 Verified ARM64 Unified Kernel Image (UKI)

Assemble the trimmed initramfs and DTB (with per-unit Bluetooth MAC injected):

```bash
KDIR=out/kernel bash uefi/boot/build-linux-files.sh out/boot/linux
```

Build and self-verify the ARM64 UKI (inside ARM64 Linux with `systemd-ukify` and `systemd-boot-efi`):

```bash
LINUX_FILES=out/boot/linux/files bash scripts/build/build-uki.sh out/boot/uki
```

Outputs `out/boot/uki/pad2-debian-<release>-<sha16>.efi`, `verification.json`, and `SHA256SUMS`.

---

## 4. Plan the Dual-Boot Partition Layout & Build the ESP Image Offline

### 4.1 Validate and Plan `sda` GPT (`scripts/install/gpt-linux.py`)

`gpt-linux.py` is strictly offline. It validates your backed-up `sda` primary + backup GPT dumps, shrinks `userdata` (refusing to leave less than 16 GiB for Android), and appends two 1 MiB-aligned partitions at the end of `sda`:
- `linux` (Linux filesystem, `--gib 64` or your preferred size)
- `esp` (FAT32 EFI System Partition, default `--esp-mib 512`; minimum 260 MiB for 4 KiB UFS sectors)

```bash
# 1. Verify your backup GPT dumps
python3 scripts/install/gpt-linux.py check \
  /path/to/pad2-backup/gpt/sda-gpt-primary.img \
  /path/to/pad2-backup/gpt/sda-gpt-backup.img

# 2. Generate new mirrored GPT images + esp-layout.json (example: 64 GiB Debian + 512 MiB ESP)
python3 scripts/install/gpt-linux.py make \
  /path/to/pad2-backup/gpt/sda-gpt-primary.img \
  /path/to/pad2-backup/gpt/sda-gpt-backup.img \
  --gib 64 --esp-mib 512 -o out/gpt
```

Review the printed partition table, SHA-256 hashes, and exact `dd` / rollback commands carefully.

### 4.2 Build the Initial FAT32 ESP Image (`scripts/install/provision-esp.sh`)

```bash
bash scripts/install/provision-esp.sh \
  --layout out/gpt/esp-layout.json \
  --uki out/boot/uki/pad2-debian-*.efi \
  --output out/boot/esp.img
```

This creates a 4 KiB-sector FAT32 image (`out/boot/esp.img`) containing your verified UKI under `\EFI\Linux\` and the dual-slot CRC-verified boot store (`\EFI\PAD2\BOOT0.BIN` + `BOOT1.BIN`) with clean **`Debian`** and **`Android`** tiles, verified by `fsck.fat -n`.

---

## 5. Apply Partition Layout, Rootfs, and ESP

> [!WARNING]
> **Double-check every device path and SHA-256 readback.** Only UFS LUN 0 (`sda`) is modified here; `sdb`–`sdf` are never touched.

### 5.1 Write the New `sda` GPT and Reformat `userdata`

1. With root ADB (or a RAM-booted Linux shell), confirm `sda` matches the exact 4096-byte sector size and total 512-byte sector count printed by `gpt-linux.py make`.
2. Push `out/gpt/sda-gpt-primary-new.img` and `out/gpt/sda-gpt-backup-new.img` (or pipe them over `adb exec-in` / `ssh`) and run the exact primary + backup `dd` commands printed by `gpt-linux.py make`.
3. Immediately run the two printed `sha256sum` readback commands and verify both match `out/gpt/sda-gpt-{primary,backup}-new.img` byte-for-byte.
4. Reboot straight into fastboot over **USB 2.0** and format the resized `userdata` so OxygenOS has a clean filesystem matching the new partition size:
   ```bash
   adb reboot bootloader
   fastboot -w
   fastboot reboot
   ```
5. Let **OxygenOS boot once** and verify Android is healthy and sees the new `userdata` size.

### 5.2 Write `rootfs.img` to `linux` and `esp.img` to `esp`

OxygenOS does not mount the new `linux` or `esp` partitions, so you can write both cleanly from root ADB (or any Linux shell):

```bash
# Confirm both new partitions exist on sda
adb shell ls -l /dev/block/by-name/linux /dev/block/by-name/esp

# Stream rootfs.img to `linux` (takes ~1-2 min), then check and expand ext4 to fill `linux`
adb exec-in 'dd of=/dev/block/by-name/linux bs=4194304 conv=fsync' < out/rootfs/rootfs.img
adb shell 'e2fsck -fy /dev/block/by-name/linux && resize2fs /dev/block/by-name/linux'

# Stream esp.img to `esp` and verify SHA-256 readback matches provision-esp.sh output
adb exec-in 'dd of=/dev/block/by-name/esp bs=4194304 conv=fsync' < out/boot/esp.img
adb shell 'sha256sum /dev/block/by-name/esp'
```

*(If `adb exec-in` is unavailable in your platform-tools version, `adb push` the images to `/data/local/tmp/` and `dd` them from `adb shell`, then delete the temporary copies.)*

---

## 6. RAM-Boot Qualification, Then Persistent `boot_<slot>` Flash

### 6.1 Test in RAM First (Never Flash Untested)

Connect over a **USB 2.0 hub or USB 2.0 cable**, enter fastboot, and check your active slot:

```bash
adb reboot bootloader
fastboot getvar current-slot
```

RAM-boot the zero-blob UEFI Shelf image once (writes nothing to flash):

```bash
fastboot boot out/uefi/shelf/candidate/pad2-uefi-shelf-avb.img
```

Verify all three before considering a flash:
1. The **UEFI Shelf menu** renders cleanly with **`Debian`** and **`Android`** tiles and responds to Volume/Power keys.
2. Selecting **`Debian`** boots into the GNOME 48 desktop (Wi-Fi, display, touch, audio, and `ssh root@172.16.42.1` over USB gadget all work; `systemctl --failed` shows 0 failed units).
3. Reboot to fastboot (`caihong-boot restart bootloader`), RAM-boot once more from a **fresh** fastboot session, and verify selecting **`Android`** boots cleanly into OxygenOS.

*(Remember [`SAFETY.md`](SAFETY.md) Rule 1: if a `fastboot boot` ever fails or stalls, perform a full reboot back into fastboot and re-check `current-slot` before retrying.)*

### 6.2 Flash `boot_<slot>` Persistently

Only after RAM qualification passes, flash the **active** slot's `boot` partition (`boot_b` if `current-slot: b`, or `boot_a` if `current-slot: a` — **never touch the inactive slot or any other partition**):

```bash
# Replace <slot> with your verified current-slot (e.g. boot_b)
fastboot flash boot_<slot> out/uefi/shelf/candidate/pad2-uefi-shelf-avb.img
fastboot reboot
```

> [!IMPORTANT]
> **Boot OxygenOS once right after flashing `boot_<slot>`!**
>
> Flashing `boot_<slot>` resets `slot-successful:<slot>=no` and `slot-retry-count:<slot>=7`. Because Linux does not call Android's `bootctl mark-boot-successful`, booting only Linux would decrement the counter on every reboot until the 8th boot triggered ABL fallback to the other slot. Select **`Android`** once on the Shelf menu after flashing so OxygenOS marks `slot-successful:<slot>=yes` permanently.

---

## 7. Everyday Updates (No Flashing Required)

### 7.1 Kernel Updates via UKI (`caihong-boot`)

After rebuilding `pad2-linux` and running `build-linux-files.sh` + `build-uki.sh`, copy the new UKI to the running tablet over USB network (`172.16.42.1`) or Wi-Fi:

```bash
scp out/boot/uki/pad2-debian-*.efi root@172.16.42.1:/tmp/
ssh root@172.16.42.1 'caihong-boot uki-install /tmp/pad2-debian-*.efi'
```

`caihong-boot uki-install` automatically:
1. Verifies the UKI PE/COFF sections (`.linux`, `.initrd`, `.dtb`, `.cmdline`, `.osrel`) before touching the ESP.
2. Temporarily lifts block read-only protection on the ESP only, verifies `fsck.fat -n`, copies the UKI to `\EFI\Linux\`, and updates `BOOT0.BIN`/`BOOT1.BIN` atomically.
3. Labels the newest kernel **`Debian`** (default) and keeps the previous working kernel as **`Debian (previous)`** for one-tap rollback (two-version retention).
4. Restores `blockdev --setro` and remounts `/boot` read-only.

Debian `kernel-install` updates hook into the same flow via `/etc/kernel/install.d/90-caihong-uki.install`.

### 7.2 Userspace `.deb` Updates

```bash
# Preview first
bash scripts/install/install-packages.sh --host root@172.16.42.1 --dry-run

# Deploy (checks OnePlus Pad 2 device-tree compatible before installing)
bash scripts/install/install-packages.sh --host root@172.16.42.1
```

### 7.3 Switching Default OS & One-Shot Android Reboot

- Change default boot entry: `caihong-boot default linux` or `caihong-boot default android` (also available in **Tablet Settings**).
- One-shot boot into OxygenOS without changing the default: use **"Restart into OxygenOS"** in the GNOME power menu, or run `caihong-boot restart android`.

---

## 8. Rollback & Returning to Stock

- **Kernel regression**: Reboot, press **Volume Up/Down** at the UEFI Shelf to pause the countdown, and select **`Debian (previous)`**.
- **Remove the UEFI Shelf (restore stock Android boot)**: Enter fastboot over **USB 2.0**, verify `fastboot getvar current-slot`, and flash your saved stock backup:
  ```bash
  fastboot flash boot_<slot> /path/to/pad2-backup/partitions/boot_<slot>.img
  fastboot reboot
  ```
- **Remove Debian & reclaim `userdata` space**: Restore your saved `sda-gpt-primary.img` and `sda-gpt-backup.img` using the rollback `dd` commands printed by `gpt-linux.py make` (with SHA-256 readback), then run `fastboot -w` over USB 2.0 fastboot so Android reformats full-size `userdata`.
- **Never relock the bootloader** unless every modified partition (`boot`, `init_boot`, `sda` GPT, etc.) has been verified 100% stock.
