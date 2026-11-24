# Safety rules and recovery

Read this before touching the tablet. The owner's priority is **never brick
it**; everything else comes second. These rules have held through all testing
so far: nothing has been written to the tablet's storage by this project.

## Current installation clarification (November 2, 2026)

The opening RAM-only/first-write wording below is historical. STATUS.md and REVERT.md record owner-approved boot_b installations from October25 onward; Debian already resides on sda15. The current boot_b backup c85dd836...7f924 matches a fresh read-only device hash. This session is preparing a normal camera-kernel update, not the first-ever install. Existing boot-chain, active-slot, verified-backup, RAM-first and concrete owner-review restrictions still apply. No new boot write has occurred during this preparation.

## Owner-approved normal update (November 3, 2026)

After exact-image RAM qualification and physical screen-only acceptance, the owner explicitly approved installation/reboot. Active boot_b was updated once with caihong-daily125.img; normal internal-root boot and camera startup/reopen passed. Verified rollback remains c85dd836...7f924. Readback differs only in the valid Linux-default NEXT record restored by the existing startup service; all other bytes, including Android/Linux payloads, match. No slot, boot-chain, partition-table, RTC or voltage change occurred. Full system sleep remains disabled. Evidence: build/daily-install-20261102/persistent-install/installed.json. This supersedes preparation-only/no-write statements above and in historical notes. Ask and receive owner readiness before further hands-on tests, reboots, module tests or disruptive service changes.

## Owner-approved full-sleep installation (November 3, 2026)

After exact-image RAM qualification and owner approval to install, enable daily sleep and reboot, build129 image f03531de...a66938 was installed once to active boot_b. A candidate-specific /etc sleep policy was enabled. Normal internal-root boot, automatic verified overlays and enabled sleep succeeded; owner accepted the desktop. Strict readback matches all bytes except the valid Linux NEXT record. Final installed physical Power sleep/wake passed with clean entry, stable desktop and chime; CX/ADSP, audio/storage and enabled policy were verified. Fresh rollback to installed125 is build/daily-sleep-20261103/rollback-daily125-boot_b.img, SHA256 d82e4d7a...def47b, verified against the device before writing. No slot, firmware, partition-table, RTC or boot-chain change occurred. Evidence: build/daily-sleep-20261103/persistent-install/.

## Rules

0. **The boot chain is untouchable: no EDL recovery has been proven on this unit** (owner, 2026-10-25; revised
   2026-10-28 — a community path exists but half of it is still missing, see "EDL" below).
   Nothing may risk anything that runs before fastboot, or fastboot itself. As long as the bootloader's
   fastboot can be reached, every other mistake can be undone from it. If it can't, the tablet is lost. That means:
   - **No writes** to the boot-chain partitions on either slot: xbl, xbl_config, xbl_ramdump, shrm, aop,
     aop_config, tz, hyp, devcfg, qupfw, cpucp, cpucp_dtb, uefi, uefisecapp, imagefv, featenabler, abl,
     multiimgoem/qti, apdp/apdpb.
   - **No writes** to what they read to start: uefivarstore, devinfo, secdata, storsec, ddr, cdt, ocdt,
     xbl_sc_*, and the partition tables of the LUNs that hold them (sdb-sdf).
   - **No changes to UFS configuration** (provisioning, boot-LUN attributes).
   - **No slot switch** (`--set-active`): it moves the boot LUN to the other slot's chain. Each one needs a separate,
     reasoned owner decision; plan C exists to avoid it.
   - **No `flashing lock`, `flashing unlock_critical`, or flashing of unknown partition names.**
   - **No EDL tools.**
   - **Official OTAs** rewrite the other slot's chain by design. They are a separate owner decision each time
     (REVERT.md section G).

   Partitions after fastboot (boot, init_boot, vendor_boot, recovery, dtbo, vbmeta*, super, userdata,
   metadata, misc, linux) can be restored from fastboot, so they are covered by rules 1-2 and the usual OK.
1. **RAM first.** Every image is tried with `fastboot boot IMAGE` (loads into
   RAM, writes nothing) before anyone considers flashing it.
2. **The first write, ever, is only `boot` of the active slot**, only after a
   verified backup of that partition, and only with the owner's explicit OK.
   Keep the backup's stock `boot_b.img` and the previous menu image (`uefi/menu/README.txt`) at hand.
3. **Never write** xbl, abl, uefi, hyp, tz, aop, devcfg, uefivarstore,
   oplusreserve1-5, devinfo, persist, nonmodemst, ocdt, secdata, spunvm,
   vm-persist, frp, ddr, cdt or any other firmware/calibration partition.
3a. **Partition tables (GPT) are never written**, with one exception the owner decides on:
   `docs/REVERT.md` R1b (sda: userdata's end moves down, a `linux` partition for Debian is
   added at the end). Done from RAM-booted Debian with read-back; undone from the saved
   live dumps (`tools/gpt-linux.py`).
3b. **One owner-approved exception to rule 3 (2026-11-16): the 12-byte off-mode-charging flag in
   `oplusreserve1`.** Bytes 14..25 of 4 KiB block 1162, right after the `oplus_charge` header, may be set
   to `allow_kpoc\0\0` at power-off, and nothing else in `oplusreserve1` or on its disk (sdf) may be
   written. Stock Android sets this field at every shutdown and ABL reads and clears it on every boot
   (LinuxLoader `0x503a0` → `0x1B15C`); without it a cable power-on after shutdown is a normal boot
   instead of off-mode charging. Exactly two writers exist, and both check the partition name, the
   header and that the field is empty, write those 12 bytes, read them back, and leave the disk
   read-only:
   - Debian's `linux/rootfs/shutdown/caihong-kpoc`, at every poweroff (lifts and restores `setro`).
   - The UEFI menu from v48 on (`uefi/menu/storage/Pad2KpocFlag.h`), only when Shut down is chosen. It
     uses the Mu-Silicium UFSDxe with v47's five integration patches (no TrustZone RPMB/GPT listeners,
     RPMB/WP/async setup or private protocols; without them Android's kernel hangs after the handoff)
     and none of v47's write gates (`build-storage-probe.py --stock-ufs-binary integrated`, driver
     SHA256 `9f99a10a…5d50`). Every UFS LUN is `Media->ReadOnly` except during that one WriteBlocks.
     It also validates the sdf disk size, disk GUID, the mirrored GPT and the partition's exact bounds.
     The menu's earlier versions write nothing and power off through Linux.
   Backup and proof: `build/uefi-boot-mode-20261116/kpoc-flag/`.
4. **Never relock** the bootloader.
5. **Anti-rollback (ARB) is the one brick that defeats every other rule here, so no firmware package is
   written, sideloaded or EDL-flashed until its anti-rollback version has been read and compared to this
   unit's.** Full explanation, measurements and the verification procedure: `docs/ARB.md`. ARB is a monotonic fuse counter; a chain whose anti-rollback version is *below* it fails secure
   boot before fastboot exists, and raising it is irreversible. **This unit is at 0** (`tools/revert-check.py
   mbn-verify`, 2026-10-24: both slots 0, xbl_config 1 — REVERT.md section D), which slot b's ARB0 702 chain
   confirms every time it boots. So the hazard here is the *opposite* of the one in the forums: it is **fusing
   a higher value**, which would permanently strand slot b's 702 chain, the 1301 OS and every ARB0 LineageOS
   build. Per 4PDA, ARB1 arrives with OxygenOS/ColorOS 16.0.3.501 and recent LineageOS/crDroid.
   - **Never install a package with a higher ARB value** without a separate, reasoned owner decision. Official
     OTAs are the normal way the fuse gets raised (REVERT.md section G).
   - **Build numbers are not the criterion, the ARB field is.** Read it from the package's own signed images.
   - Older-than-1301 stock firmware is still an owner decision each time for unrelated reasons (hardware
     support, the 702/1301 pairing this unit depends on), not because ARB forbids it.
   - The matching full package is on the backup drive: `OPD2403EEA_16.0.5.1301(EX01)_REVERT.zip`. The return to
     stock and the boot menu install, step by step with rollback: `docs/REVERT.md` (it lists every rule it touches).
6. **Slot changes** (`fastboot --set-active`) and anything else that changes
   state need the owner's explicit OK each time.
   **Owner clarification, 2026-10-27:** routine reboots between Linux and OxygenOS
   and deploying test kernels are authorized without repeated confirmation.
   Continue to test images by RAM boot first. This does not authorize boot-chain
   changes, slot changes, EDL-dependent recovery, or casual voltage changes; the
   restrictions above remain in force.
7. **No UEFI variable writes** from Linux before any internal install: keep
   QSEECOM/uefisecapp from writing (RubyLegend's patch 0057 allow-lists
   `oneplus,pad2`; review before enabling anything that uses efivars).
8. **Third-party binaries** (prebuilt kernels/images from other projects) only
   with the owner's consent.
9. Linux may not write PMIC state Android relies on. The RTC is read-only to
   Linux (no `allow-set-time`); keep it that way. Do not send charger
   configuration (float voltage, FCC) to the ADSP without a reason
   (`docs/KERNEL-NOTES.md` #5).

   **Owner clarification, 2026-10-30:** charger-setting changes are authorized.
   Changes that could cause physical device damage or hard-bricking still require
   the owner's informed approval. When uncertain, reverse engineer the exact
   Android values first. This supersedes the earlier blanket no-charger-changes
   instruction, including for the reviewed bounded input-current probe; it does
   not relax boot-chain, partition, slot, RTC or persistent-PMIC restrictions.

10. **Crash dumps** (owner-approved 2026-10-24): with `qcom_scm.download_mode=mini
    qcom_scm.minidump_dest=storage`, XBL writes a minidump to the `rawdump` partition
    after a panic (as on stock). Linux only reads it (`caihong-crash`, opened read-only)
    and never erases it. Backup: `partitions/rawdump.img`.

## Stock recovery hangs on this unit (2026-10-25)

With OxygenOS 1301 on slot b's 702 firmware and Magisk's init_boot, **stock recovery hangs** on the orange-state
screen with no USB device, whether boot_b holds our menu image or the untouched stock boot.img. **Every way into
recovery leaves `boot-recovery` in misc:** `adb reboot recovery`, and also the bootloader menu's own "Recovery mode"
entry (observed: the hang repeated on every restart until misc was cleared). So there is no safe way into stock
recovery right now. Use fastbootd (`adb reboot fastboot`) for anything recovery would be needed for. If recovery gets
entered anyway:
1. Hard reset (power + volume up, 30 s), then volume down to reach fastboot.
2. `fastboot boot build/out/caihong-boot-oos1301-android-only-ffc38b4a.img` (RAM only). ABL starts Android in
   recovery mode with adb and root but no display.
3. Back up misc's first 4 KiB, then the owner runs
   `adb shell su -c 'dd if=/dev/zero of=/dev/block/by-name/misc bs=32 count=1 conv=notrunc,fsync'`.
4. Reboot normally.

## Recovery

| Situation | What to do |
|---|---|
| Tablet frozen / black screen / any hang | Hold **power + volume up for 30 s**. Then **volume down** while it restarts reaches fastboot. |
| Linux running with the USB network | `ssh root@172.16.42.1 caihong-boot restart bootloader`: a clean shutdown, then straight to fastboot, no buttons. (Avoid `adb reboot fastboot` from Android: it leaves a recovery request in misc that the menu cannot run.) |
| Fastboot menu unresponsive / screen goes black, or the PC sees `05C6:900E` | The Mac's direct USB 3 path makes slot b's ABL loop on "DP toggled for SS CDP" and crash into Qualcomm dump mode. **Use a USB 2.0 path (a hub, or a USB 2 cable).** Hard reset, then retry. |
| ABL shows the "已进入Fastboot / hold power 6-10 s" mascot for a `fastboot boot` | ABL rejected the image (this unit's ABL rejects header-v2 images). Harmless; boot something else. |
| `current-slot` changed to `a` after failed boots | ABL's A/B fallback. With the owner's OK: `fastboot --set-active=b` (slot b holds LineageOS). |
| Android boots instead of the menu | Expected when the boot is a charger, RTC, crash or one-time Android restart (`oplusboot.mode` other than normal/reboot/modem): the menu hands those straight to Android. |
| The countdown is on Linux, not the default | Expected after a plain restart from Linux (`oplusboot.mode=modem`, restart reason 0x28 from `caihong-restart`), and after the rare Android modem-crash restart. Press a volume key to stop it and choose. |
| Linux does not start after new Linux files | From Android or a RAM-booted Linux, rename `EFI/PAD2/LINUX/*.prev` back (an ESP write, same procedure as `caihong-boot linux-files`). Android is unaffected. |

RAM does not survive resets on this unit (XBL wipes it), so logs from a crash
have to come out over USB while Linux is still alive (`tools/capture.sh`).

## EDL (Qualcomm emergency download), observed 2026-10-25

- **ARB:** the mechanism, this unit's measured value and what may never be flashed: `docs/ARB.md`.
- **Secure boot is fused on** (`getvar secure: yes`). XBL checks ABL's OnePlus signature, so a patched ABL never runs.
  That is one more reason rule 3 forbids boot-chain writes, and why the orange-state notice can't be removed.
- **Ways in that work on this unit** (owner, OxygenOS 1301 on slot b's 702 firmware):
  - `adb reboot edl`;
  - the button combination: off, both volume keys held while plugging in USB.

  Both give USB `05c6:9008` ("QUSB_BULK"), the boot ROM waiting for a Sahara host. With nothing talking to it, the
  tablet resets after about a minute and boots normally.
- **Ways in not tried:**
  - the automatic one: a corrupt xbl lands in EDL by itself;
  - test points inside the case.
- **Entering EDL writes nothing. Recovering through it needs a firehose programmer the device's PBL accepts**, and
  OnePlus's own programmers additionally enforce VIP (only images listed in a signed digest table may be written)
  or a server-issued token. A patched programmer for this device family now exists (below), but no full EDL
  firmware package does, so EDL is **still not** a safety net and the rules stay as they are.
- **Don't run EDL tools against this tablet** (bkerler's `edl`, leaked loaders, MSM tools) without a reviewed plan:
  a wrong loader or command there can erase partitions.

### The 4PDA recovery path, assessed 2026-10-28

`EDL Keys/` in this repo is the Firehose set attached to post #247 of 4PDA thread 1092496
("OnePlus Pad Pro/Pad 2 - Прошивки", `Rainbow, OPD2404; OPD2403`), by user **Anrehon** (OnePlus Pad 2 12/256),
2026-04-15, archive password `edl`. He patched it himself after bricking and recovering his own OPD2403 on
2026-03-28 (the `.melf`'s timestamp is that day), having refused the ~$100 paid-service route. The same file set
is what OplusEDLTool v3 auto-downloads under its dropdown entry "8 Gen 3 NEW"; a second user (`just_doks`)
recovered an OPD2404 with it in 2026-06. It is **not** keys or an auth token, despite the folder's name.

What the three files are, verified offline (hashes, certificate chains and signatures checked locally):

| File | What it is |
| --- | --- |
| `OPPO_SM8650_New_Chimera_V1.0.21_patch5.melf` | Container of 5 nested ELF images; two are aarch64 firehose programmers. `tools/revert-check.py mbn-verify` on all five: `segments OK`, `chain OK`, **`root c785747dff01f3f8`** — the same OnePlus root as both slots' own images, which this unit's fuses accept every day — and `arb 0` (one image 1, as `xbl_config` is). Two chains are embedded: Qualcomm `CASS - SBL4` → `SRoT MBNv7 Image Signing Root CA 6`, and OPLUS `SM8650 Attestation` → `OPLUS ROOT CA 1`. The two double-signed images report `sig n/a`, which is the tool's known layout limitation and what stock `xbl`/`tz` also report — **not** evidence of tampering. Where the VIP patch lives is therefore not established. |
| `OPPO_8Gen3_Digest.elf` | OPLUS-signed VIP digest table: partition names, image filenames and SHA-384 hashes. Internally consistent, chain verifies to `OPLUS ROOT CA 1`, and its ECDSA-P384 signature verifies against the OPLUS attestation leaf (signed region `0x0..0x1b0`). Its contents are **project 23867**, an SM8650 phone — caihong is 23978. This does not block it: bypassing VIP is what the patched programmer is for. |
| `OPPO_8Gen3_Sign.bin` | The digest table's 256-byte RSA signature, padded to 4096 bytes. |

Caveats, in order of importance:

- **Acceptance is PK_HASH-dependent.** Anrehon built this against OPD2403 and told an OPD2404 owner it would work
  only "if the PK_HASH matches the one I have on OPD2403", offering to re-patch otherwise. Nothing here has been
  tried on this unit, and the only real test is on the device: PBL verifies against fused key hashes, so no offline
  check can predict it. A programmer PBL rejects is simply refused — that part is harmless.
- **The other half is missing: an ARB1 full EDL package.** The thread's two links (`dfs-serverauto-in.allawnofs.com`,
  OnePlus's own CDN) are signed URLs and have expired. Without one there is nothing to flash. ARB1 applies to
  OxygenOS/ColorOS 16.0.3.501 and above and to recent LineageOS/crDroid; the index is raised irreversibly, and a
  package with a lower index will not install. The "GDPR" global package is the one documented to work on every
  variant including the Chinese OPD2404.
- **The documented success case had an unlocked bootloader and no screen lock or accounts.** With a locked
  bootloader the thread's author will not promise a cross-region package works at all.
- **Getting into EDL on a dead unit is its own problem.** On this unit, alive, `adb reboot edl` and the volume-key
  combination both work (above). On the bricked units in the thread neither did: a `hydra v2 pro EDL cable` (with
  button) reached EDL but not Firehose, while a plain buttonless `EDL v2 cable` (youkiloon, AliExpress) worked
  first try. One tablet left sitting in EDL drained until its charger controller refused to charge, and had to be
  opened and the cell charged directly.
- **A slot switch onto an ARB0 chain is the one brick this path may not fix** (thread posts #509, #547: if you
  switch to a slot holding lower-index firmware, "you can't do anything yourself any more"). Independent
  confirmation of why rule 0 forbids `--set-active`.

If an ARB1 package is ever obtained: review `rawprogram*.xml` and `patch*.xml` before pointing any tool at them —
they decide which LUNs and sectors get written, and a wrong-device `rawprogram` is a better way to brick this
tablet than anything this project has attempted. Flash-time notes from the thread: tick "auto reboot after flash"
and "protect LUN5", confirm no LUN-5 rows loaded, untick `persist`, accept the prompt to merge the logical
partitions into `super`, and afterwards run `fastboot wipe-super super_empty.img` before any custom ROM.

## RAM boot can still change slot state (November 11, 2026)

UEFI tests demonstrated unexpected switches from b to a without an explicit
set-active command, including while b remained successful with retries remaining.
Offline analysis of saved slot-B ABL (SHA256
6af41e7b46761d9cc3c5633a5101fed451153885957e977a38924ab955bc7712)
found a separate AVB2 error handler that selects a bootable alternate and resets
without first marking the current slot unbootable. The exact error triggering the
observed failures remains under investigation.

`fastboot boot` does not flash the test image, but **is not guaranteed to leave
persistent slot state unchanged**. A failure in the bootloader's image-loading or
verification path can change it. RAM-first remains necessary, not sufficient.
After any failed boot/USB boot acknowledgement, query current-slot and stop on a
change; do not immediately send another image. Recovery slot changes still need
explicit owner approval. Check slot before each disruptive step in a separate
operation, so an unexpected result can actually stop the next command.

The tablet was recovered to b with the owner's approval; the old installed menu
and Android work. No further boot experiments are authorized by this note. Current
work is offline diagnosis before another UEFI test or installation proposal.

## Failed RAM-boot session is not reusable (2026-11-12)

Offline analysis of this unit's saved slot-B ABL and Keymaster establishes a
second reason not to retry `fastboot boot` after it returns or stalls. Successful
native authentication sends Keymaster command `0x201` (SET_ROT) before BootLinux.
Keymaster sets a one-time in-memory latch. A second SET_ROT in that same secure
application instance returns `0xffffffff` with
`KM_ERROR_ROOT_OF_TRUST_ALREADY_SET`; ABL maps this to `EFI_LOAD_ERROR` and its
VB2 error cleanup invokes slot fallback. This requires no USB corruption.
Bounded original-instruction replay confirms the latch and error-dispatch path;
the historical failing run has no captured secure-service trace.

- Allow at most one RAM-boot attempt per fresh full-device boot. After a failed,
  returned, or uncertain boot attempt, stop automated retries. Responsive
  fastboot, a successful download, or unchanged slot flags do not clear this rule.
- Before a future attempt, require a real device reset that restarts the secure
  boot session, then inspect the active slot. A USB reconnect or re-entering a
  command loop is insufficient. Do not switch slots automatically.
- Check image packaging and native load-address bounds offline before testing.
  Retain a previously qualified compressed wrapper until a raw wrapper has a
  correct, independently verified load/relocation contract.
- Reinitializing USB alone cannot fix the one-time Keymaster state. Do not patch
  ABL, Keymaster, or their protection checks, and do not suppress slot fallback.
- `fastboot boot` does not flash its image, but native verification/fallback can
  change persistent slot state; it is not guaranteed to be wholly write-free.

The USB retry lifetime defect remains real. Further analysis of UsbfnDwc3Dxe
shows its freed transfer buffers stay in a private reusable uncached pool, not
the general heap. Ordinary AVB allocations cannot be assumed to overwrite them.
Their involvement in the observed slot switch is unproven; the SET_ROT path
provides a separate deterministic same-session failure mechanism.

## Owner-approved ESP creation (2026-11-13)

The owner explicitly approved shrinking Linux and adding the rehearsed ~513 MiB
EFI System Partition on sda. This is a narrow additional exception to rule 3a.
The operation completed once in qualified v19 RAM maintenance, after fresh full
source and backup SHA256 checks matched. Linux ext4 now has 28,409,856 4K blocks;
entry15 ends at LBA61174527, and entry16 occupies LBA61174528..61305850.
All other GPT entries are unchanged. Both GPT readbacks and the full empty FAT32
ESP readback matched the approved images. Independent GPT validation passed.
Linux desktop boot and new layout were verified; Android boot also passed,
confirmed by the owner and adb boot_completed=1 on slot _b.
No boot image, boot-chain, slot-selection, or Android-partition write was issued.
Evidence: build/uefi-esp-provision-20261113/. The original full Linux backup is
build/uefi-recovery-r1-20261112/linux-before-esp-verified.img.
The ESP is empty; this does not install UEFI or qualify file-based OS boot.
Installed Linux automatically discovers it at /boot; existing udev protection
sets it read-only. Future update integration must address that intentionally.

## Installed UEFI follow-up (2026-11-13)

The preceding empty-ESP status records the provisioning checkpoint. The ESP now
contains verified Linux boot files, their manifest and redundant saved menu
entries. Owner-authorized v25 is installed on boot_b; exact partition SHA256
readback matches the candidate. Normal installed Linux, display/touch/sleep-wake,
and Android boot completion passed. No slot switch or GPT repair was issued.
V25 exposes only the main data disk to standard filesystem drivers and retains
strict mirrored-GPT validation there; firmware LUNs stay outside discovery.
The restricted UFS write gates remain in force. Linux /boot is read-only, with
an fstab automount and saved prior fstab. A second normal installed Linux boot
verified mount persistence, block write protection and all Linux boot file hashes.
Evidence: build/uefi-installed-gpt-20261113/.

## Debian writes to the ESP (2026-11-16, owner-approved)

Two narrow Linux-side ESP write paths exist (`linux/rootfs/bootnext/caihong-boot`); the ESP
stays read-only at block and mount level otherwise.
- Tablet Settings' Default system (`linux/rootfs/bootnext/caihong-boot default`): one
  `boot-store-tool --default` commit to `EFI/PAD2/BOOT0.BIN`/`BOOT1.BIN`, only BootOrder
  changed, the newer slot never overwritten. Stops the `/boot` automount, requires
  `fsck.fat -n` clean before, lifts and restores block read-only on sda16 only.
- One republication of the menu's Linux initramfs (`EFI/PAD2/LINUX/initrd.gz` and its
  `LINUX.BIN` manifest) without ChatGPT's runtime stand-ins over the Startup units, by the
  same procedure. The previous pair is kept in `build/uefi-linux-file-20261113/`; the new
  one and its diff are in `build/uefi-boot-mode-20261116/linux-initrd-r1/`. Linux booted
  from it automatically. Later publications go through `caihong-boot linux-files`, which
  keeps the running set on the ESP as `*.prev`.
"Restart into OxygenOS" writes no storage: only the PMIC restart-reason byte (SDAM1 0x48),
as every Android and Linux reboot does. So does the `caihong-restart` hook on a plain Linux
restart (reason 0x28, only when the byte is still 0).
