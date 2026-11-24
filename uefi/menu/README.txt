Pad 2 UEFI Linux/Android menu — installed status (2026-11-23)

The d20 SMBIOS correction is installed on boot_b with owner approval, SHA256
25e5c1519d102ca79004b304fef9f263eec779786728208a7e5b595645ebb8b2. Slot b and
Android boot verified. The first Linux attempt caught a mismatch in Image.efi.
Read-only recovery confirmed the firmware and four other ESP files matched,
then Image.efi was replaced from its verified copy with the rollback preserved.
Normal Linux boot verified boot_b and all ESP hashes, Linux 7.3.0-caihong, and
OnePlus Pad 2 in GNOME About. Rollback is d20 (c73caed7…bf96). Evidence is in
build/gnome-settings-20261122/firmware/persistent-install/.

Pad 2 UEFI Linux/Android menu — installed status (2026-11-20)

d20 is installed on boot_b (SHA256 c73caed7d3c53f19d54b86d9e26724630f19038199135f540a432702c6a9bf96):
v52-r1 plus USB Removable disks on the Shelf with hot-plug (gate r6, charger drivers on demand,
quiet USB teardown before an OS, one Type-C dual-role retry), built without --usb-session-log.
Build: POWER=build/uefi-usb-daily-20261118/gate-r6/PmicGlinkDxe.usb-power.efi
EXTRA="--usb-charger-on-demand --compact-payload" sh build/uefi-usb-daily-20261118/build-d2x.sh d20
(output renamed build/uefi-usb-daily-20261118/d20/candidate/pad2-daily-usb-d20-gzip-avb.img).
RAM-tested once (d18/d19 with the session log, d20 without), installed with the owner's OK, readback
verified (d20/install/). Rollback: v52-r1 (02bb2a3b...a308), then v51-r1.

Pad 2 UEFI Linux/Android menu — installed status (2026-11-18)

v52-r1 is installed on boot_b (SHA256 02bb2a3bddda3b8016a23b2719d12273710a1fe01e3ef23d063b1c8b5752a308):
v51-r1 built with --fast-start (storage/patch-fast-start.py). QcomChargerDxeLA and ChargerExDxe
are left out of caihongPkg's APRIORI/DXE lists (stock XBL already ran its own copy before ABL;
nothing in the image depends on them) and the BootShim's MMU-off splash blank is removed (SEC's
stage-5 marker blanks with caches on). Shim entry to first menu paint: 3.19 s -> 1.05 s,
measured with the --boot-profile timing build (storage/patch-profile.py, storage/Pad2ProfileBds.h;
runs in build/uefi-timing-20261118/). RAM-tested on Android (boots, charges) and Linux, installed
with the owner's OK, readback verified. Rollback: v51-r1 (26c7e70c...3dff), then v50-r2.
Same build command as v51 plus --fast-start; copied as
build/uefi-fast-20261118/v52-r1/candidate/pad2-v52-fast-gzip-avb.img.

Pad 2 UEFI Linux/Android menu — installed status (2026-11-17, night)

v51-r1 is installed on boot_b (SHA256 26c7e70c5e87e0813b01a4d4a42081e022f91f53f8ad6e898aa184f1a6563dff):
v50-r2 with the owner's chosen "Shelf" layout (design/menu-prototypes.html, A). Entries are
large 4-bit icon masks (design/make-shelf-icons.py -> storage/Pad2ShelfIcons.h; Tux by Larry
Ewing and The GIMP), four per page, a countdown line redrawn on its own, one status line, and
Reboot / Shut down / Fastboot along the bottom. Fastboot (storage/Pad2RebootReason.h) writes
ABL's "bootloader" restart reason (PMK8550 SDAM1 0x7148 = 0x04) through EE 0's own SPMI channel
after checking ownership and that no other reason is pending, reads it back, then cold-resets.
Keys stop at the ends (Pad2MenuPolicy.h). design/render-shelf.sh renders the layout on the
host from the real drawing code. RAM-tested (layout, keys, Fastboot, Debian) and installed
with the owner's OK; readback verified. Rollback: v50-r2 (0d3459fa...4a8), then v49-r1.
Builder output name is still pad2-v48-native-kpoc-gzip-avb.img; copied as
build/uefi-shelf-20261117/v51-r1/candidate/pad2-v51-shelf-gzip-avb.img.

Pad 2 UEFI Linux/Android menu — installed status (2026-11-17, evening)

v50-r2 is installed on boot_b (SHA256 0d3459fa3c378c5d651064827820fdfddb84d8d9fd92c95b452793f8255a34a8):
v49-r1 plus boot polish. Volume up moves up the list (Pad2MenuPolicy.h). The managed menu
draws off-screen and copies only rows that differ from its last frame (Pad2ManagedMenu.h);
it never reads the scanout buffer, which is uncached (v50-r1 did, and stalled for seconds).
patch-boot-mode.py drops the green ExitBootServices success bar, shows one centred
"Starting <entry>" screen after a choice (console progress lines hidden; failures clear it
and print at the top left), and applies the top-left console (GraphicsConsole DeltaX/Y = 0).
A saved EFI application starts on a cleared top-left console. Same build command as v49;
the builder still names the output pad2-v48-native-kpoc-gzip-avb.img, copied as
build/uefi-polish-20261117/v50-r2/candidate/pad2-v50r2-polish-gzip-avb.img.
RAM-tested on Android and Linux, installed with the owner's OK, readback verified.
v49-r1 (fbca0233...4423) is the rollback.

Pad 2 UEFI Linux/Android menu — installed status (2026-11-17)

v49-r1 is installed on boot_b (SHA256 fbca0233f17bfd88f3464893c127b3fdee0160bafe20e405034ff857530e4423):
v48 plus one policy change. A plain restart from Linux leaves PMIC restart reason 0x28
(linux/rootfs/shutdown/caihong-restart), ABL reports it as oplusboot.mode=modem, and the
menu counts down to the first Linux entry instead of the default. Android's power-menu
Restart reports oplusboot.mode=reboot and counts down to the default (Android) as before.
Verified on the tablet: Linux restart -> Linux unattended; Android Restart -> Android;
restart into OxygenOS -> Android directly. build-storage-probe.py still names the image
pad2-v48-native-kpoc-gzip-avb.img; the installed copy is
build/uefi-boot-mode-20261117/v49-r1/candidate/pad2-v49-linux-restart-gzip-avb.img.

v48 (v48-r4, 632d7781e1416c02c369e39bd4c3f63a308fd0f08111ba083745764f484a1553) is the rollback:
the ABL boot-mode policy (charger/RTC/crash/one-time boots go straight to Android, with
nothing drawn) and a native Shut down that sets ABL's allow_kpoc flag, so a cable-connected
shutdown becomes off-mode charging and then stays off (docs/SAFETY.md rule 3b). Storage uses
the Mu-Silicium UFSDxe with v47's five integration patches and no write gates
(storage/build-storage-probe.py --stock-ufs-binary integrated). Then v47-r6 (7d24c8cc...), then v25.

Rebuilding it from source (repro/build-boot.sh runs both steps):
  make-mu-tree.sh VOLUME      the Mu-Silicium tree: upstream at pinned commits, patches/,
                              the menu sources, uefi-caihong's DTB, Binaries-eea, a pinned venv
  storage/build-storage-probe.py --stock BOOT.img --mu-volume VOLUME
                              --source-manifest mu-sources.json and the v48 flags
                              (storage/make-container.py replaces the hand-made v10 image)
With the pinned builder image this reproduces 632d7781... byte for byte (2026-11-16).
build-linux-files.sh builds the ESP's EFI/PAD2/LINUX files; Debian publishes them with
caihong-boot linux-files (docs/DEBIAN.md).

The rest of this file is the earlier record.

Pad 2 UEFI Linux/Android menu — installed status (2026-11-13)

V25 is installed on boot_b and has booted Linux normally. Live partition readback
matches SHA256 ebbac7f96d0467c15bcebec727c982dd694cc7515b7c11b73bf42070d61dfa75.
Display, touch and sleep/wake passed the owner check. Normal reboot from Linux
reached Android directly, confirmed by the owner and adb (boot_completed=1, _b).
Android is the five-second default; Volume cancels the countdown and changes
selection, Power selects. The old menu is retained as a verified rollback image.

Linux loads from verified files on the ESP, with no embedded Linux references.
Saved entries use redundant ESP files containing EFI_LOAD_OPTION records; this
is not persistent firmware SetVariable support or efibootmgr compatibility.
A saved generic EFI application has passed load/start/return testing. Runtime
EFI services remain disabled. USB boot discovery, reboot/shutdown/fastboot menu
items and menu touch input are not implemented yet.

V25 isolates the main data disk before filesystem drivers start. Its primary
and backup GPT validation stays strict. Firmware LUNs are excluded, avoiding
an installed-boot-only mismatch in boot_b slot attributes and backup table CRC.
No GPT repair or vendor boot-chain modification was made. Exact vendor cause
of the inconsistent backup checksum remains unproven.

A read-only /boot automount was added to Linux with an fstab backup. A second
normal installed Linux boot verified automount persistence, block write protection
and all five Linux boot file/manifest hashes. Evidence and rollback details are in:
  ../../build/uefi-installed-gpt-20261113/
  ../../build/uefi-managed-menu-20261113/

Historical baseline and offline investigations (not current installed status)

profiling/ now contains a separate, offline-validated timing-only derivative
(v13). It preserves compressed loading and records startup phases for later
Linux inspection. Its full build recipe reproduces v10 first, then independently
produces both v12 and v13. See profiling/README.txt; no device timing is claimed.

Current reference: v10, SHA256
  d1ff604c2f921e71a87b3d06ed0ad16fd63ab2a161e19ef13b3739b5b9efc1f8
The v9 reservation fix passed two Linux boots and Android. The v10 diagnostic
clipping correction passed the Android visual check. Do not silently extend one
version's hardware qualification to every later image or to persistent startup.

Offline raw comparison: v12, SHA256
  ec4e0c3ac2884a26ce33d0a102392b5c5d802329e13de1dc82e031ed3d935370
It removes the outer gzip and corrects ARM64 text_offset to 0x80000. Firmware
instructions and all OS payloads are byte-identical to v10. Original ABL load
address/size instruction replays and stock-chain AVB checks pass within their
recorded models. This is NOT hardware- or installation-qualified, and there is
no measured speed improvement yet. See the manifest for limits and test gates.

Reproducing the retained candidate
Run tools/reproduce-baseline.py with --baseline pointing to the exact private
v10 image and --output-dir pointing to a nonexistent evidence directory. It
requires the retained pad2-uefi-menu-v10-20261111 Docker volume and pinned local
builder image, clones the source volume read-only, rebuilds with network disabled,
verifies exact FD/shim hashes, then prepares the raw comparison. It invokes no
device tools and retains its new work volume. The original OS payloads are
preserved; this does not claim a clean-room Linux/Android build.

tools/prepare-raw-comparison.py can independently reproduce v12 from exact v10.
Both tools refuse existing outputs. package-install.py adds and verifies the
established unlocked-device algorithm-NONE AVB packaging, without changing boot
payload bytes. It does not sign the image or change verification policy.

All 39 mapped firmware source files in this snapshot match the retained v10
builder. patches/ preserves integration changes; caihongPkg/ belongs under
Platforms/OnePlus, Sec/ under Silicon/Silicium/SiliciumPkg, basecore-added/ under
Mu_Basecore. Menu .c/.h/.S files belong in the BootManagerLib there, except
GraphicsConsole.c and Pad2ConsoleScale.h, which belong in Mu_Basecore's
MdeModulePkg/Universal/Console/GraphicsConsoleDxe directory.

Base revisions: Mu 3aa95a72d469234755e2bcf2841ec6c0e83863e9;
platform ab99def46d0389743cc95ba2645221373768f2a7;
Mu_Basecore cfb93724a06ff86ff5ba971413368a7809ee42a5.
The reproducible build fixes SOURCE_DATE_EPOCH=1794398400. Without this, the
SMBIOS compiled date changes the compressed firmware volume. Do not use the
older parent build-uefi.sh as though it builds this candidate.

Failure history and boundaries
- v7 omitted its AVB footer. File-backed stock-chain libavb reports invalid
  metadata (6); the native error path selects the other eligible slot and resets.
- v11 used raw ARM64 text_offset=0xA7100000 as an offset from the native kernel
  region. The calculated address 0x14F100000 exceeds the native window. The
  original native load gate returns EFI_BUFFER_TOO_SMALL.
- A failed late RAM boot can leave secure Keymaster SET_ROT already committed.
  Retrying in that same firmware session causes SET_ROT rejection, mapped to
  EFI_LOAD_ERROR and the native slot-fallback path. Original-instruction replay
  supports the chain; no historical runtime trace was captured.
- USB cleanup also leaves pointers to freed private-pool buffers. Their use is
  demonstrated; USB corruption is not established as the slot-switch cause.
- After any failed or uncertain RAM boot, require a full-device reset before
  another attempt. Responsive fastboot or another download is not a fresh
  secure boot session. Follow docs/SAFETY.md; never automate retry or slot repair.
- Native warning timers exist, but the ten-second warning is not on the normal
  successful RAM-boot path. The actual pre-menu interval remains unmeasured.

Current capabilities and next architecture
Linux uses EFI, then mounts the existing internal root. Initrd adapters preserve
old root files for rollback. Android uses a native ARM64 handoff with the original
ABL boot data. Firmware variables are RAM-only, Linux uses efi=noruntime, and UEFI
storage drivers are omitted. Generic OS registration/loading is not implemented.
The menu explicitly stops if a block protocol appears; adding storage requires a
separate, reviewed change, not just enabling a driver. Future standard Boot####
entries need storage-backed EFI loading and a deliberate persistence design.
Windows and a second Android installation remain separate platform-support work.

Evidence and work log:
  build/uefi-overnight-20261112/WORKLOG.txt
  build/uefi-overnight-20261112/source-reconciliation.json
  build/uefi-overnight-20261112/firmware-reproducibility.json
  build/uefi-overnight-20261112/raw-comparison/
Private reverse-engineering reports are retained in the existing
Documents/Codex/2026-11-11/oneplus-pad2-uefi investigation folder.

Hardware progress (2026-11-13)
The new ~513 MiB ESP was provisioned with owner approval; installed Linux and
Android passed afterward. v20 opened its FAT32 filesystem after correcting the
restricted driver FlushBlocks operation to a no-op (all writes remain denied).
v21 then passed exact EFI/PAD2/PROBE.EFI file LoadImage/StartImage/return on hardware.
These are dedicated read-only RAM probes, not a change to the installed menu or
the retained v10 baseline. Linux OS boot from ESP and persistent boot variables
remain unqualified. Evidence: build/uefi-file-probe-20261113/test-record.json.

v22 Linux-from-ESP hardware pass (2026-11-13)
Candidate43634236ce1330e325adc33a675958afbab66f640fdd8a0431a0583f8ae479c1
booted the normal Linux desktop via standard device-path LoadImage of
EFI/PAD2/LINUX/Image.efi, with file-loaded DTB/initrd/command line. User accepted
display, touch and Power wake; runtime EFI/root/services checks passed. Platform
warnings remain. This is one RAM boot, not installation qualification. Exact v10
payloads remain embedded for byte-reference checks only on the Linux path.
Future work: repeat qualification, test Android on exact image, remove reference
payload coupling, kernel-update integration and durable standard boot entries.
Evidence: build/uefi-linux-file-20261113/.

2026-11-13: v23 external-Linux hardware qualification
Exact image SHA256 7c4e8eed592430fd067bb0fd3676fa3ad85bb1a646f9e5119188d56a3a20bc02.
Two Linux boots reached the desktop with user-confirmed display/touch; distinct
runtime boot IDs, graphical.target active, zero failed units, ramoops registered,
ESP block read-only. Watched five-second default boot reached Android directly;
adb boot_completed=1, slot B. User estimated another five seconds between the
handoff message and logo; no source or cause of that delay established here.
Manifest LINUX.BIN is installed and verified; installed boot image unchanged.
Evidence: build/uefi-reference-free-20261113/hardware-test.json and runtime logs.

Persistent-entry follow-up: Pad2BootImport.h provides read-only snapshot selection
and standard EFI_LOAD_OPTION views, not yet menu-integrated. Distinguishes absent,
corrupt, conflicting and unreadable stores; rejects BootNext without a durable
consumption backend. Existing codec/transaction tests plus importer scenarios pass
ASan/UBSan. No runtime efivars support and no new firmware storage-write capability.

2026-11-13: v24 managed-entry candidate (not installed/hardware-qualified)
Image SHA256 5b56a664b5452791ccd1787e1c9ac59a444e597a46c29863bdcdd2cbc86b24bd.
Read-only BOOT0.BIN/BOOT1.BIN import before the menu; standard EFI_LOAD_OPTION
snapshots, BootOrder/Timeout, vendor-path platform Android/Linux entries and
ordinary EFI file entries. HD()+File() paths resolve against discovered FS handles;
ambiguous matches fail. Generic applications can return to the menu. Recovery
Android/Linux choices remain if the store is absent or invalid; corrupt-store
warnings disable auto-boot. BootNext is refused without durable consumption.
Linux-side boot-store-tool uses preallocated regular files, inactive-slot updates,
fsync barriers/readback and a cooperating-writer lock. Hardware power-loss behavior
is not established. managed-entries.py creates snapshots offline, rejects unsupported
fields, and never overwrites an output. Runtime efivars remain disabled.
User requested installation; exact-image RAM validation and fresh boot_b rollback
verification remain prerequisites. No further tablet action yet in this step.
See build/uefi-managed-menu-20261113/PROGRESS.json for the handoff/test plan.
