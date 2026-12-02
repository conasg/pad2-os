# Safety Rules and Recovery

> [!CAUTION]
> **Read this entire document and [`ARB.md`](ARB.md) before touching your tablet.**
>
> All instructions, scripts, firmware, and kernel code in this project are provided **"AS IS" under GPL-2.0-only without warranty of any kind**. The authors and contributors accept **no liability** for bricked hardware, data loss, voided warranty, or tripped anti-rollback fuses. The golden rule of this project is: **never risk bricking the tablet — everything else comes second.**

---

## Core Safety Rules

### Rule 0 — The boot chain is untouchable (no proven universal EDL safety net)

Nothing may risk anything that runs before fastboot, or fastboot itself. As long as the bootloader's fastboot mode is reachable, almost every higher-level mistake can be undone. If fastboot cannot be reached, the tablet may be permanently lost.

- **Never write** boot-chain partitions on either slot (`_a` or `_b`):
  `xbl`, `xbl_config`, `xbl_ramdump`, `shrm`, `aop`, `aop_config`, `tz`, `hyp`, `devcfg`, `qupfw`, `cpucp`, `cpucp_dtb`, `uefi`, `uefisecapp`, `imagefv`, `featenabler`, `abl`, `multiimgoem`, `multiimgqti`, `apdp`, `apdpb`.
- **Never write** calibration, identity, or early-boot state partitions, nor the GPTs of the LUNs holding them (`sdb`–`sdf`):
  `uefivarstore`, `devinfo`, `secdata`, `storsec`, `ddr`, `cdt`, `ocdt`, `xbl_sc_*`, `persist`, `nonmodemst`, `spunvm`, `vm-persist`, `frp`, `oplusreserve1`–`5` (except the strictly bounded 12-byte off-mode charging flag in Rule 3b).
- **Never change UFS provisioning or boot-LUN attributes.**
- **Never run `fastboot --set-active`** casually — switching to an inactive slot with a lower anti-rollback (ARB) firmware chain can cause an **unrecoverable hard brick** (see [`ARB.md`](ARB.md)).
- **Never run `fastboot flashing lock`, `fastboot flashing unlock_critical`, or flash unknown partition names.**
- **Never run EDL tools** (`edl`, leaked firehose programmers, MSM tools) against a working tablet.
- **Official OxygenOS OTAs** rewrite the inactive slot's boot chain and may permanently raise the ARB fuse. Always check ARB before accepting or sideloading an OTA.

Partitions *after* fastboot (`boot`, `init_boot`, `vendor_boot`, `recovery`, `dtbo`, `vbmeta*`, `super`, `userdata`, `metadata`, `misc`, `linux`, `esp`) can be restored from fastboot, so they are governed by Rules 1–3 below.

### Rule 1 — RAM-boot first (`fastboot boot`), max once per fresh boot

Every new UEFI boot image must be tested in RAM via `fastboot boot IMAGE` before anyone ever flashes it to `boot_<slot>`.

> [!IMPORTANT]
> **Two critical ABL/Keymaster quirks discovered during bringup:**
> 1. **A failed `fastboot boot` session is not reusable.** On this tablet's ABL + Keymaster, authenticating an image sends Keymaster command `0x201` (`SET_ROT`), setting a one-time in-memory latch. A second `fastboot boot` in the same bootloader session returns `KM_ERROR_ROOT_OF_TRUST_ALREADY_SET`, which ABL treats as `EFI_LOAD_ERROR` and responds to by invoking **A/B slot fallback** — changing persistent slot state even though nothing was flashed.
> 2. **Hard-reset after any failed, hung, or uncertain RAM boot.** Allow **at most one `fastboot boot` per fresh power-on/reboot**. After any failure, perform a full reboot back into fastboot and inspect `fastboot getvar current-slot` before sending another image.

### Rule 2 — Only flash `boot` of the active slot, after a verified backup

- Before writing anything to the tablet, take a verified full read-only backup with `scripts/extract/backup_partitions.sh` and keep your stock `boot_<slot>.img` and `sda-gpt-{primary,backup}.img` safely offline.
- Only ever flash `boot` of the **active** slot (e.g. `fastboot flash boot_b ...` when `current-slot: b`), and only after that exact image passed RAM qualification.
- **Boot OxygenOS once after flashing `boot_<slot>`**: flashing `boot` resets `slot-successful:<slot>=no` and `slot-retry-count:<slot>=7`. Because Linux does not call Android's `bootctl mark-boot-successful`, every Linux-only boot decrements the counter until the 8th reboot triggers ABL fallback to the other slot. Booting OxygenOS once sets `slot-successful:<slot>=yes` permanently.

### Rule 3 — Bounded storage writes (GPT, ESP, and `oplusreserve1`)

Under Debian, `rootfs/udev/70-caihong-ufs.rules` marks `sdb`–`sdf` and every partition on `sda` except `linux` **read-only at the block layer** (`blockdev --setro`) and hides them from `udisks`. Only three narrowly bounded write exceptions exist:

- **Rule 3a (`sda` GPT — one-time dual-boot setup)**: Shrinking `userdata` on UFS LUN 0 (`sda`) to append `linux` and `esp` via `scripts/install/gpt-linux.py`. Only performed offline-validated with mirrored primary+backup CRCs, SHA-256 readback verification on the tablet, and original GPT dumps saved beforehand for rollback.
- **Rule 3b (`oplusreserve1` 12-byte `allow_kpoc` flag — off-mode charging)**: Stock Android writes `allow_kpoc\0\0` to bytes `14..25` of 4 KiB block `1162` in `oplusreserve1` (immediately after the `oplus_charge` header) at shutdown, and ABL reads and clears it on the next boot so a plugged-in USB cable enters off-mode charging instead of a full boot. Two strictly bounded writers exist, and both validate the partition name, header magic, and empty target field before writing those exact 12 bytes, reading them back, and keeping all storage read-only:
  - **Linux**: `rootfs/hooks/caihong-kpoc` at power-off (temporarily lifts and restores `blockdev --setro` on `sdf`).
  - **UEFI Shelf**: `uefi/src/menu/Pad2KpocFlag.h`, only when **Shut down** is chosen. The open-source SM8650 UFS driver (`uefi/src/storage/Pad2UfsHc.h`) initializes every UFS LUN with `Media->ReadOnly = TRUE`, disables `PartitionDxe` backup-GPT auto-repair, and enforces a **hardware UFSHCI doorbell write guard** (`mPad2UfsAllowWrite`, default `FALSE`) that blocks any SCSI write command at the controller level except during that single validated 4 KiB `oplusreserve1` sector update.
- **Rule 3c (ESP writes via `caihong-boot`)**: The FAT32 ESP (`/boot`) stays read-only at both block and mount level. `caihong-boot` (`default`, `uki-install`, `uki-remove`, `uki-sync-labels`, `linux-files`) acquires an exclusive lock, stops `boot.automount`, requires `fsck.fat -n` clean, temporarily lifts `blockdev --setro` on the ESP partition only, commits atomically, verifies `fsck.fat -n`, and restores read-only mode on every exit path.

### Rule 4 — Never relock the bootloader

`fastboot flashing lock` with a modified `boot` image or modified `sda` GPT will fail Android Verified Boot and can brick the device. Never relock while Linux or the UEFI Shelf is installed.

### Rule 5 — Anti-Rollback (ARB)

Anti-rollback is a monotonic hardware fuse counter enforced by PBL/XBL before fastboot starts. Raising the fuse is irreversible, and booting a firmware chain whose ARB index is lower than the fused counter fails secure boot permanently.

- Never flash, sideload, or EDL-flash any firmware package without checking its ARB index first (`scripts/install/revert-check.py` — see [`ARB.md`](ARB.md)).
- Build numbers are **not** reliable indicators of ARB; always inspect the signed images inside the package.
- Per community reports, OxygenOS/ColorOS 16.0.3.501+ and newer custom ROM firmware packages raise ARB from `0` to `1`.

### Rule 6 — USB 2.0 ONLY in fastboot

Direct USB 3 (5 Gb/s) connections — especially from Apple Silicon Macs — cause ABL's USB stack to loop on `"DP toggled for SS CDP"` and crash into Qualcomm dump mode (`05C6:900E`).

- **Always use a USB 2.0 hub or a USB 2.0 cable whenever the tablet is in fastboot mode.**
- Once booted into Linux, USB 3/2 cables work normally.

### Rule 7 — Runtime hardware protections under Linux

- **No UEFI runtime variable writes**: Keep `efi=noruntime` on the kernel command line so Linux never writes `uefisecapp` / `uefivarstore`.
- **RTC stays read-only**: Do not enable `allow-set-time` on PMK8550 `/dev/rtc0` (Android depends on the PMIC RTC offset). Offline clock persistence is handled safely in userspace by `cli/caihong-rtc-offset`.
- **`fwupd` stays masked**: `rootfs/build-rootfs.sh` masks `fwupd.service` and `fwupd-refresh.*` so nothing attempts firmware updates against UFS/UEFI partitions.
- **Crash dumps**: `caihong-crash` only reads `rawdump` read-only and never erases it.

---

## Recovery Reference

| Situation | What to do |
| --- | --- |
| Tablet frozen / black screen / hang | Hold **Power + Volume Up for ~30 s** to force a hard reset, then hold **Volume Down** as it restarts to enter fastboot. |
| Reboot straight to fastboot from running Debian | Over USB debug network: `ssh root@172.16.42.1 'caihong-boot restart bootloader'` (clean shutdown into fastboot via PMIC restart reason, no buttons). |
| Fastboot unresponsive, black screen, or host sees USB `05C6:900E` | ABL crashed on a USB 3 link. Switch to a **USB 2.0 hub or USB 2.0 cable**, hard-reset (Power + Vol Up 30 s → Vol Down), and retry. |
| ABL shows *"已进入Fastboot / hold power 6-10 s"* on `fastboot boot` | ABL rejected the boot image header/format. Harmless; reboot to fastboot cleanly before retrying a valid image. |
| Linux fails to boot after a kernel update | Reboot, press **Volume Up/Down** during the UEFI Shelf countdown to pause, and choose **`Debian (previous)`**. |
| Bootloader regression after flashing `boot_<slot>` | Enter fastboot over USB 2.0, check `fastboot getvar current-slot`, and restore your verified stock backup: `fastboot flash boot_<slot> backup/partitions/boot_<slot>.img`. |
| Android boots straight past the Shelf menu | Expected for charger, RTC, crash, or one-time `"Restart into OxygenOS"` (`oplusboot.mode=android`) boots — the Shelf intentionally hands those straight to OxygenOS. |
| `current-slot` flipped unexpectedly after a failed boot | Stop and inspect `fastboot getvar all`. Only switch slots after verifying both slots' firmware compatibility and ARB index (see [`ARB.md`](ARB.md)). |
| Stock recovery hangs on orange-state screen | On some unlocked OxygenOS + Magisk setups, entering stock recovery leaves `boot-recovery` in `misc` and loops. Avoid `adb reboot recovery` and the bootloader's "Recovery mode" entry; use `fastboot` instead. If stuck, hard-reset to fastboot and clear the first 32 bytes of `misc` only after backing up `misc`. |

Note: XBL clears RAM on reset on SM8650, so kernel logs from a live crash must be captured over USB (`172.16.42.1`) before reboot, or inspected afterwards from `rawdump` if minidumps are enabled.

---

## Why EDL (Qualcomm Emergency Download) Is Not a Safety Net

- **Secure boot is fused on** (`getvar secure: yes`): PBL verifies every Firehose programmer against fused key hashes, and stock OnePlus programmers additionally enforce VIP digest tables or server tokens.
- **No freely available official EDL packages**: Official OxygenOS full EDL packages are not publicly distributed, and community-patched programmers are PK_HASH- and ARB-dependent.
- **EDL cannot fix an ARB0 slot-switch brick**: Community reports confirm that switching onto a slot holding firmware below the fused ARB counter cannot be self-recovered even with EDL cables/tools.
- **Accidental EDL entry (`05c6:9008`) is harmless**: If you accidentally hold both volume keys while plugging in USB while powered off, do **not** run any EDL tool — wait ~60 seconds or hold Power + Volume Up to reboot normally.
