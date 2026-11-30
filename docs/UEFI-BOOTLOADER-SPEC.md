# OnePlus Pad 2 UEFI bootloader specification

Status: working specification, 15 November 2026. The installed Android and Linux menu works. USB firmware handoff, connected shutdown, UEFI touch and automatic removable-media discovery still require qualification.

The tablet should behave like a conventional ARM64 computer: power on, see a readable boot menu promptly, choose an operating system, and boot it without rewriting firmware. Android remains the default after five seconds. Linux kernels and additional EFI applications should live on ordinary filesystems and be maintained by the installed operating systems.

## User requirements

| Requirement | Required behavior | Current position |
| --- | --- | --- |
| Normal startup | Show the menu promptly with Android selected and a five-second countdown | Installed and tested; startup latency needs measurement and improvement |
| Linux | Load kernel, device tree, initrd and command line from the ESP | Installed and tested, including clean display, touch and sleep after handoff |
| Android | Preserve the original vendor kernel and boot data and boot directly | Installed and tested; persistent recovery requests must be explained clearly |
| USB | Automatically discover attached compatible media and add entries | Returning ARM64 EFI application tested; current research build starts USB explicitly |
| Input | Volume and Power always work; touch supports the same choices | Buttons work; packet/policy bridge tested offline; SPI backend and UEFI touch integration remain |
| Power actions | Reboot, shutdown and enter bootloader fastboot | Reboot tested; explicit checked shutdown built/tested offline in r21, connected power-off unqualified; fastboot action not qualified |
| OS updates | Kernel packages update ESP files without boot partition flashing | External loading works; UKI/publication/recovery prototypes tested offline; live updater and acceptance/rollback integration remain |
| Persistent choices | Save default, timeout, order and installed EFI entry paths | Checked ESP registry works; persistent standard EFI variables are not implemented |

The final interface must not require the user to interpret stage codes, memory addresses, PMIC state or driver ownership. Those details belong in an optional diagnostics screen and engineering records.

## Platform boundaries

The current design runs after the stock Qualcomm and OnePlus boot chain. ABL loads an Android-format image containing our UEFI environment. Installing the menu changes the active slot's boot image; it does not replace XBL, ABL, secure firmware or the PMIC boot configuration.

Android and Linux share the menu but use different handoffs. Android retains vendor bootloader data and the stock kernel. Linux enters through its ARM64 EFI stub with platform-specific device-tree and memory reservations. Generic EFI applications use normal `LoadImage` and `StartImage` services.

A standard EFI executable is an ARM64 PE/COFF application using services the platform actually provides. An arbitrary OS still needs support for this tablet's device tree, storage, display, interrupt controller and other hardware. A working UEFI menu does not establish Windows compatibility, provide PC ACPI tables, or make an x86 EFI executable runnable.

Bootloader fastboot remains the recovery boundary. Automatic slot switching, boot-chain updates, unlocking or relocking and partition resizing are not normal menu operations. Kernel updates must not change GPT or the active A/B slot.

## Startup state machine

The intended sequence is:

1. Validate the loaded container, saved native handoff and platform identity.
2. Preserve required RAM regions, install the display console and draw the menu shell.
3. Open the restricted main storage device and ESP; import valid saved entries.
4. Start the five-second Android countdown once the normal menu is usable.
5. Evaluate USB attachment and power role. Discover eligible USB media automatically and add entries without changing the selected default.
6. Accept button or touch input. Explicit interaction cancels the countdown for that session.
7. Prepare the selected image completely, then finish any active device sessions before transferring ownership to the OS.

Display and input should become usable before optional USB discovery. A slow drive must not leave the user staring at the native fastboot logo. An attachment, asynchronous scan completion or diagnostic repaint must not move the selection beneath the user's finger.

The default remains Android when USB is inserted. Automatic discovery does not mean automatically executing removable code. A USB entry requires selection unless the user explicitly saved that medium as a default. A returning EFI application goes back to the menu with its status and does not change the persistent default.

If controller or firmware initialization partially changes hardware state, failure cannot be treated as an empty USB scan. The menu must either complete verified cleanup or show a terminal recovery screen. Booting an OS after an unresolved power or DMA failure is prohibited.

## Display and menu

Use the panel's working native framebuffer and readable font scaling. Lowering the framebuffer resolution solely to enlarge text is unnecessary. Obtain geometry and stride through qualified display services where possible; retain the known platform mapping only as an explicitly bounded fallback.

Use a plain, high-contrast interface with large labels and touch targets. Show the selected entry, timeout, boot-source identity and a short status message. No micro labels. Put diagnostic text at the top left of a cleared screen, with wrapping that preserves whole lines. A bottom progress indicator may show startup or handoff activity; it must not overlap labels or expose raw stage and value overlays in daily builds.

The menu must accommodate more than two operating systems, long entry names, unavailable media, power actions and a diagnostics page. Scrolling or pagination must keep selection visible. An unavailable entry explains why and remains distinguishable from an operation that has already begun.

Examples of user-facing errors include “Android cannot start because recovery was requested”, “USB drive disconnected”, “Linux boot files do not match their manifest”, and “USB shutdown failed; restart required”. Avoid the generic “Android boot data unavailable” when a specific validated reason is available.

## Button and touch input

Volume changes selection; Power activates it. Button input remains available if touch initialization fails. Debounce and release detection must prevent a Power press used to wake the tablet from activating a boot entry inadvertently. A held key must not launch repeated actions.

Touch should expose `EFI_ABSOLUTE_POINTER_PROTOCOL` if the platform can support it reliably. The UI should translate absolute coordinates into its logical layout, account for display orientation and process one primary contact. Selecting an entry requires a completed press and release on the same target. Sliding, cancellation, missing releases and stale contacts must not trigger an action.

The Linux NT36532 touch implementation and the board's bus, reset, IRQ and firmware configuration are reference material. Linux touch working does not establish UEFI touch support. The offline decoder now has a pinned F1 wire/normalized-buffer contract and differential checks against the OEM function bodies. A separate feed adapter protects contact identity, release position and no-new/error/layout distinctions before the menu policy. Neither is wired to an EFI input interface or the actual menu. Existing notes record interaction between touch firmware and display initialization; preserve the panel handoff and do not assume arbitrary firmware loading is harmless.

A touch driver must document firmware provenance, RAM ownership, bus and power dependencies, interrupt teardown, contact-release semantics and OS handoff. Prefer a usable native interface if one exists. If a new adapter is needed, start with bounded polling and an explicit cleanup contract rather than taking over unrelated firmware interrupts.

Acceptance includes corners, edges, portrait and landscape coordinate transforms, missed release, multi-contact rejection, sleep-independent cold starts and Linux/Android touch after UEFI interaction.

## Internal storage and ESP

Retain the tested main-data-disk isolation. The standard partition and FAT stack must not inspect firmware-LUN GPT copies simply to find boot files. ABL can change A/B attributes on those LUNs; strict comparison of their primary and backup tables previously prevented installed boot even though the data disk was valid.

The data disk's primary and backup GPT, entry CRCs, partition bounds and ESP identity remain checked. Media and filesystem reads must honor the actual block size, alignment and DMA contract. An empty ESP or missing optional boot file is different from a failed read.

The existing ESP is `/dev/sda16` in Linux and is mounted read-only during ordinary use. Stable partition GUIDs identify it; Linux device numbering is not the persistent boot identifier. UEFI should continue to read internal storage without enabling general writes while its persistence backend is under qualification.

Boot operations never resize Linux, create another ESP or rewrite partition tables. Additional OS installations use an explicit installer workflow with their own partition planning.

## Persistent boot entries

The current firmware reads two checked 64 KiB files, `EFI/PAD2/BOOT0.BIN` and `BOOT1.BIN`. They hold a generation-numbered registry containing standard `EFI_LOAD_OPTION` payloads, an order and timeout. This is an ESP-backed registry, not functioning runtime EFI NVRAM. The actual build includes standard variable entry points with RAM-emulated non-volatile storage (`PcdEmuVariableNvModeEnable=1`), so successful variable writes do not persist through reset.

The current limits are 32 options and a menu timeout no greater than 60 seconds. Import chooses a valid unambiguous generation, rejects conflicting records and uses recovery choices when the store is absent or invalid. Its read-only importer explicitly refuses a pending `BootNext` because it cannot durably consume it.

The long-term compatibility target is standard `Boot####`, `BootOrder`, `BootNext`, `BootCurrent` and `Timeout` semantics. A conventional OS tool such as `efibootmgr` will work only after runtime variable services, durability and OS access have been implemented and tested. Do not present the current registry as that support.

The persistence backend must preserve the previously committed generation through an interrupted update, validate a complete new generation before publication, reject ambiguous generations and read back the committed state. A checksum detects corruption; it is not authentication.

`BootNext` must be consumed durably before launching its image. Otherwise a failed test can become a permanent one-time boot loop. A failure to consume it must stop automatic use of that choice, retain normal recovery entries and explain the problem. Ordinary menu browsing must not create storage writes.

Power actions and transient diagnostics are not persistent automatic boot targets. Missing removable media does not delete the saved entry; show it as unavailable and continue with normal choices.

## Operating system registration

A distribution can register a standard EFI executable using an EFI load option and a stable device path once an appropriate registration tool or durable variable backend exists. Registration is an installer action, not an automatic consequence of copying an arbitrary OS directory.

The removable-media fallback `EFI/BOOT/BOOTAA64.EFI` requires no saved entry. Additional discovery mechanisms such as the Boot Loader Specification or a distribution's systemd-boot or GRUB are separate adapters, to be implemented and tested explicitly. The menu must not guess kernel command lines or device trees from filenames.

Keep the platform adapters for Android and the existing Linux installation distinct from generic EFI applications. Generic execution must provide the selected device path, loaded-image context and optional data correctly. An EFI child that returns is unloaded only when it is safe to do so, and its failure status is reported without hiding the normal OS entries.

## Linux loading and kernel updates

Today Linux is loaded from four ESP files: `EFI/PAD2/LINUX/Image.efi`, `pad2.dtb`, `initrd.gz` and `cmdline.utf16`. `LINUX.BIN` is a 192-byte manifest binding their lengths and SHA256 hashes. The loader checks their bounds and structure, supplies the initrd and device tree, and starts the EFI kernel. The current configured maxima are 128 MiB for kernel and initrd, 2 MiB for the DTB and 8192 bytes for the UTF-16 command line. Those are current loader limits, not UEFI limits.

This already separates kernel maintenance from firmware flashing. A package that changes only `Image.efi` will fail the existing manifest check, however; updates must publish a coherent kernel, DTB, initrd, command line and manifest together.

The target update workflow is:

1. A package hook stages a versioned payload set on the ESP while Linux is running.
2. It verifies architecture, file structure, size bounds, free space and hashes before publishing an entry.
3. It retains the last known-good payload set and entry.
4. It publishes the new entry and a recoverable default change using a qualified commit protocol.
5. After a successful new boot, Linux marks that version accepted through the supported persistence path. A failed version remains available for diagnosis but must not replace the last known-good recovery choice permanently.

Do not rely solely on FAT rename being power-loss atomic. Define ordering, file and directory flushes, generation records and readback for the actual update backend. Fault injection must cover power loss between every publication step.

The update journal and active-transaction index belong on the independently bound Linux filesystem, separate from the ESP. Acquire the live lease and durably arm the index before creating the transaction journal; an unresolved update must block a fresh one after restart. Journal phase is evidence of attempted work, not write authority or the final publication outcome. Recovery must inspect the actual registry and referenced payload before deciding whether an update committed, then assess storage protection/health separately. Offline ext4/VFAT crash tests cover publication and active-index recovery, with original crash images preserved. This is virtual-storage evidence, not physical UFS or a complete updater qualification. The recovery matrix, index protocol and retained results are in [the kernel-update design](UEFI-KERNEL-UPDATES.md#durable-active-update-index).

The indexed update coordinator now enforces the normal/recovery metadata phases and acknowledged worker checkpoints offline. Access and mount intents precede stage creation; any failed guard or cleanup entry revokes publication for that owner. Reopening a transaction in the same boot permits recovery only. Native ownership, actual protection/mount observations and namespace-worker supervision must still be integrated before this can become a live package updater. A committed payload remains preserved even when its final worker acknowledgement is lost.

The native Linux storage layer now has a health-gated write-access primitive that retains its original owner and exclusive partition claim through flag mutation/readback. Contexts are tied to the creating process and namespaces. This primitive is not yet connected to the indexed updater, writable worker mount or package hook, and it is not exposed as a daily-use command.

A Unified Kernel Image is a desirable future option because it packages boot artifacts together. ARM64 platform DTB and initrd handling must be demonstrated with the selected stub before replacing the current loader. A standard boot manager can then manage versioned entries, with a small Pad2-specific platform layer retained where necessary.

Current Android/Linux boot arguments disable EFI runtime services. Smooth file-based updates do not require enabling EFI variables, and runtime variable support must not be enabled casually as a shortcut. Kernel updates must not overwrite Android's boot payload, the menu image or vendor firmware.

## Android and recovery requests

Android requires the original vendor kernel, valid saved native FDT, bounded native initrd and a complete command line. Recovery-mode data must not be launched as normal Android. Preserve vendor boot data rather than reconstructing it from guessed values.

A persistent Android boot-control-block request is distinct from the EFI entry registry and from the PMIC reboot reason. The November15 failure was a `boot-recovery` command with `recovery --fastboot` arguments in `misc`. It survived resets and RAM tests; clearing the backed-up 32-byte command restored normal Android. A RAM boot is therefore not proof that no earlier persistent recovery request exists.

Daily firmware should show a specific recovery-request explanation. It must not silently clear recovery instructions that an OS updater may intentionally have set. Any automatic clearing policy would need a separate design proving when the request is stale. Recovery and update requests must never be confused with a normal Android boot selection.

The Fastboot menu action means bootloader fastboot, not userspace fastbootd. Passing text to `ResetSystem` is insufficient on the current PSCI implementation because it ignores reset data. Use only a qualified reboot-reason mechanism with verified encoding and scope; never switch slots to enter fastboot.

## USB discovery and power

Always attempt eligible attached-media discovery automatically in the final daily design. The current explicit “Start USB boot” action is a research constraint, not the finished behavior. Discovery must work at cold boot and after hot insertion without requiring the user to enter a diagnostics menu.

Attachment and power role are separate. A Mac cable or charger may supply external power while the tablet is a USB device; the firmware must not enable source boost into that connection. Automatic discovery should skip an ineligible role with a readable status rather than turn the normal Android boot into an Access Denied stop before any state changes. Powered hubs and dual-role docks require separate qualification; they are not assumed equivalent to an unpowered direct adapter.

USB session startup currently requires the original authenticated ADSP firmware because the charging connection controls the role and source supply. The adapter verifies the PMIC OS-state transition, reserves firmware memory, loads the device tree and ADSP, establishes the charging channel, obtains source permission and checks the supply before starting native USB and the standard host stack.

Keep the established conservative source-current budget and voltage checks until new hardware profiles are independently qualified. Never change battery charge voltage, charge current, ship mode or PMIC wake sources merely to make USB enumeration succeed.

For each eligible medium, discover its partitions and readable FAT filesystem, look for the ARM64 removable fallback and validate the executable before listing it. Wrong-architecture images, malformed paths and truncated files must not execute. A zero-error scan with no files is different from a valid boot entry.

The UI should show a useful device or volume label and allow rescan. Repeated scan and returning EFI applications must reuse the owned session rather than initialize duplicate controllers, power clients or IOMMU domains. Disconnecting a drive must invalidate its transient paths safely.

## USB and DSP ownership at handoff

Before an OS takes over, stop role-monitor callbacks, disconnect the owned USB stack, halt the host, release DMA mappings and owned IOMMU resources, disable drive boost, restore the prior port role, close the charging channel, stop the owned DSP session and restore normal PMIC OS mode with readback. Obtain a fresh EFI memory map after cleanup and before final handoff.

Use the native core's qualified release sequence. Do not add guessed QMP reset, regulator or QSCRATCH writes as a second independent owner. The actual xHCI operational-register base is derived from its capability length rather than assumed from a pasted address.

The reused xHCI stop routine already polls for HALT but originally ignored its returned timeout. The prepared correction propagates that failure before releasing DMA schedules or controller ownership. Native UsbConfig propagates a failed disconnect. A failed halt must therefore be terminal for the research session; it cannot be reported as successful cleanup.

A session must not attach to an existing SMP2P driver or overwrite an existing outgoing shared-memory item. The DSP stop channel uses incoming item 443 and outgoing 429, local host 0 and ADSP host 2. Publish `master-kernel`, observe `slave-kernel`, require READY and a fresh stop acknowledgement, clear the owned request, then proceed to native secure shutdown. Do not substitute an SSR restart flag for a stop acknowledgement.

Logical interrupt client IDs are not hardware table indices. The original UEFI IPCC table maps logical client 8 to physical index 6 in the qualified image. Derive and compare the runtime route using the pinned native table, including relocation checks, before notifying the DSP.

Software polling limits do not bound a native secure call that never completes. Existing SMC continuation observations show repeated returns with X0=1 during secure shutdown. A display progress indicator or watchdog is not proof of safe cancellation. Never bypass the failure and launch an OS with unverified DSP ownership.

### ExitBootServices contract

The research image currently intercepts the first actual `ExitBootServices` call while ordinary Boot Services are still available. It performs owned cleanup, restores the original service and table checksum, and returns `EFI_INVALID_PARAMETER` without entering the firmware core. The child must refresh its memory map and retry. Returning applications retain the session; explicit power actions finish it before reset.

The standard systemd stub has passed this bridge in a real EFI VM with an observing child. Separately, the retained tablet kernel binary has now booted through the corrected source-built systemd stub and the unchanged production bridge with a virtual-board DTB and minimal VM initramfs. Its first intercepted exit runs cleanup once; the actual kernel retries and reaches a successful core exit and the test initramfs. This proves that kernel binary's retry behavior under VM firmware, not the exact tablet-profile UKI, native Qualcomm cleanup or physical memory reservations. The close upstream Linux reference retries once with its existing memory-map buffer and reruns map processing; its allocation helper provides 32 descriptor slots of headroom. Qualify actual post-cleanup capacity and the second exit on the tablet, including error paths. A normal refresh must not depend on allocating a larger buffer after the first exit attempt.

This is a deliberate integration bridge, not an ordinary exit-notification callback. Native DSP cleanup uses Boot Services and must not run after the core accepts a memory map or begins its exit notifications. Validate the service-table identity, reject recursive cleanup and restore the original service exactly once. Test a child's normal retry, failed retry, unexpected return and a changed service pointer. Long-term integration should place equivalent preparation in an owned platform boot path without relying on an undocumented child-specific hook.

## Shutdown and reboot

Reboot should return to the installed menu and preserve defaults. Shutdown must stay off with no cable and with an ordinary connected charger or Mac cable, matching normal Android behavior. Test those conditions separately, including USB host use before shutdown.

The original UEFI action maps shutdown to PSCI SYSTEM_OFF; a connected restart is not automatically explained by that call alone. Stock charging code sends a shutdown notification, and the PMIC reset-type configuration is another distinct layer. Both need correct readiness, transport and result handling.

The public Pad2 source defines warm reset as 1 and shutdown as 4. Its generation3 PON register offsets differ from older offsets, and the board exposes distinct HLOS and PBS resources. These are reference facts, not authorization for a raw register recipe. Do not mask USB wake triggers or use ship mode to imitate shutdown.

Only report “Shutdown acknowledged” when a correctly matched reply was actually received, its receive buffer was returned successfully, and transmit completion was observed. Native transport success, an uninitialized result or a no-op caused by an unavailable link is insufficient. A failed or malformed acknowledgement must retain useful diagnostics and require reset after a partial hardware transition.

The original pinned PMIC receive parser has no shutdown-opcode `0x47` branch. Actual ARM replay shows it returns `EFI_INVALID_PARAMETER` for that packet while still returning the buffer; the enclosing callback does not preserve that parser status as a reliable transport result. The previous adapter observed the ACK before forwarding it, so an injected receive-release failure could be hidden by a successful enclosing poll. The revised offline adapter owns only a matching reply during an active shutdown, returns its buffer exactly once through the original native release routine, and latches release failure before permitting success. Unrelated and inactive callbacks retain native handling. The replay covers both relocation bases, the original parser and release bodies, old negative controls, malformed layouts and inactive forwarding. It does not establish the remote ACK contract or explain the previously photographed `EFI_COMPROMISED_DATA`.

Before testing the revised shutdown path, retain separate results for transmit, poll, receive release, matching/rejected ACK and final reset. Record the last header and bounded packet length without treating unrelated traffic as completion. A failing native release is terminal even if the enclosing poll returns success. No reset or “acknowledged” message may precede these checks.

Menu integration distinguishes a fresh menu from an active USB host session. Historical combined builds through r19 did not enable `PAD2_SHUTDOWN_NOTIFY`, so fresh Shut down went directly to `ResetSystem`; a driver-level ACK replay did not test that action. The prepared r21 candidate explicitly connects its menu action to the new delivery path, enabled only with the exact diagnostic driver. Fresh shutdown starts the checked firmware/channel path without requesting USB source mode or drive power. Shutdown after USB use stops the monitor, quiesces the host, disables drive power, restores the prior Type-C role and disarms the exit hook, while keeping the charging channel and DSP live for notification. It does not first run the OS-handoff cleanup, which would close the channel too early. Both paths validate protocol/RX identity and exact private-code fingerprints before startup or teardown, require application-level entry, and serialize the notification at notify priority. The code fingerprints reject the actual older r19 PMIC driver even though its image size and public entry locations match. Only successful delivery permits final system-off. Failure at any partial-transition step is terminal. Reboot and OS handoff retain their separate, complete cleanup contract.

The composed offline driver retains a twenty-word shutdown snapshot separate from USB property diagnostics: phase; send and poll statuses and native results; poll/RX counts; bounded last header and length; receive disposition and release status; ACK/rejection flags; final status; TX completion and readiness flags. No packet payloads, pointers or arbitrary FIFO contents are exposed. `shutdown-usb-integration-r1` exercises the public protocol wrapper and actual receive chain at three image bases, including above 4 GiB, with independent USB and channel regression suites. The r21 menu clears the framebuffer/console and renders a readable top-left failure report, identifying an unstarted delivery explicitly. Sixty-seven sanitizer cases execute the production menu action and preparation with injected failures and verify no power-off on failure. Actual firmware-volume PE bytes contain this path; the packaged image passes source, layout and baseline-preservation checks. Physical connected power-off and both OS handoffs remain unqualified on this image.

The final shutdown route should reuse the smallest qualified native sequence. Starting the full firmware stack simply to power off is acceptable only if its memory, proxy votes, callbacks and lifecycle are understood; a separately proven simpler platform route may replace it.

## Startup time and responsiveness

Measure separate intervals: physical power to ABL, ABL to first UEFI frame, first frame to usable input, storage discovery, optional USB startup, menu selection to EFI handoff, and handoff to the OS logo or first Linux output. Log both cold and warm boots, with and without external power and removable media.

The observed roughly ten-second native logo and roughly five-second Android handoff delay are measurements reported by the user, not proven unlocked-bootloader timers. Attribute each delay using the path actually executed before proposing removal. Optional discovery must not inflate the no-drive path silently.

Initial engineering targets, to be revised from measurements, are: a usable menu within one second of reaching our own entry point; visible selection feedback within 100 ms; and no artificial delay after an explicit OS choice. These do not promise control over the preceding vendor boot chain. The chosen five-second default countdown is deliberate and should remain visually distinct from initialization delay.

## Diagnostics and evidence

Daily builds show short, readable progress and actionable errors. Engineering builds add an optional page with build identity, selected source, timestamps, exact failing operation and status, memory or transport context relevant to that operation, and cleanup state.

Capture failure data once in a stable layout. Do not scroll the critical check off screen with unrelated charging output. Preserve the first error and recent operation trace in RAM; export through Linux or a separately qualified diagnostic path when available. Do not make a failing USB device the only route to its own error log.

Keep immutable image hashes, exact source and native-driver pins, build volume identity, before/after evidence and hardware outcomes. Distinguish static review, executed original-code replay, modeled hardware boundaries and real device qualification. A test that manually supplies the disputed runtime value is not independent evidence for that value.

## Qualification matrix

| Area | Required cases |
| --- | --- |
| Installed boot | Repeated cold and warm Android defaults; Linux selection; correct slot; rollback image available |
| Linux | Clean display, touch, sleep/wake, correct root and read-only ESP, ramoops reservations |
| USB | Cold insertion, hot insertion, removal, direct adapter, hubs, USB2 and USB3 media, wrong architecture, returning app, repeated rescan |
| USB handoff | USB app then Linux; USB app then Android; USB app then Reboot; all from fresh same-image sessions |
| Shutdown | Cable removed, charger attached, Mac attached, after USB host session; verify stays off |
| Touch | Edges, transforms, release/cancel, multiple contacts, failed initialization, OS handoff |
| Registry | Torn generations, conflicting generations, missing media, full store, correct one-time consumption |
| Kernel update | Interrupted staging/publication at each boundary, old version boot, new version boot and acceptance, failed-version fallback |
| Recovery | Invalid native Android data, stale recovery request, missing ESP, corrupted manifest, button-accessible fastboot |

Test faults where they matter: halt timeout must retain DMA storage; driver ownership changes must prevent freeing another instance; a missed acknowledgement must prevent PAS shutdown; a failed registry commit must preserve the prior generation.

## Delivery stages

The next attended image is r21: it retains the corrected native interrupt route and checked halt failure, and adds the explicitly routed shutdown action with separate diagnostics. Qualify fresh connected shutdown, USB-to-Linux and USB-to-Android cleanup, then shutdown after USB use on fresh runs of this exact image. Keep the installed daily menu unchanged until the required repeat boots and power conditions pass.

Next qualify connected shutdown and the bootloader-fastboot action. Study the original/native and published Pad2 shutdown paths together; do not substitute register guesses for missing ownership or transport evidence.

Then enable automatic attachment discovery with a prompt menu and defined role/failure behavior. Qualify direct media first and expand dock/hub support with an explicit power-role matrix.

Develop touch as an independent input feature so buttons remain a dependable recovery path. Complete the versioned kernel-update and persistent-entry backend before advertising conventional OS registration or EFI-variable support.

## Evidence and implementation references

- [UEFI touch design](UEFI-TOUCH-DESIGN.md) records exact wiring, matching firmware, native SPI stub evidence and tested input policy.
- [Linux kernel update design](UEFI-KERNEL-UPDATES.md) defines standard image compatibility, staging, persistence and rollback.

- Installed boot and ESP evidence: `build/uefi-installed-gpt-20261113/hardware-status.json` and installed v25 readbacks.
- Android recovery incident: `build/uefi-next-20261114/android-recovery-20261115/status.json` and exact misc backups.
- Current lifecycle investigation: `build/uefi-power-usb-20261113/PROGRESS.txt`.
- Initial native receive/release replay and revised offline adapter: `build/uefi-next-20261114/shutdown-rx-release-r1/qualification.json` and `FINDINGS.txt`. This historical component stage precedes the full r21 build; the prepared r19 image is unchanged.
- Composed USB/shutdown driver and separate diagnostic results: `build/uefi-next-20261114/shutdown-usb-integration-r1/qualification.json`, `FINDINGS.txt` and `executed-source/`. The compiler differs from the historical USB driver; current offsets are freshly bound and checked, rather than copied from the old image.
- Full r21 RAM-only menu candidate: `build/uefi-next-20261114/usb-power-boot-r21/qualification.json`, `NEXT-TEST.txt`, actual source/FFS checks and native loading comparison. It is not installed or hardware-qualified.
- Closest published source snapshots and claims review: `build/uefi-next-20261114/phy-pon-review-20261115/pad2-provenance.json` and `ASSESSMENT.txt`.
- ESP registry and Linux files: `uefi/src/storage/Pad2BootStore.h`, `Pad2BootImport.h`, `uefi/src/menu/Pad2ManagedMenu.h`, `uefi/src/storage/Pad2LinuxManifest.h`, `Pad2ExternalLinuxFiles.h`.
- USB lifecycle and native route: `uefi/src/usb/Pad2UsbPowerSession.h`, `Pad2UsbHostQuiesce.h`, `Pad2DspStop.h`, `Pad2DspIpcRoute.h`.
- Published Pad2 core: [OnePlus Android16 Pad2 source](https://github.com/OnePlusOSS/android_kernel_oneplus_sm8650/tree/e1f46f10a7037f88e53094011a987c457c8ab918).
- Published Pad2 board trees: [OnePlus Pad2 device tree source](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8650/tree/3b0ed1b3edbcbffec3fdf43e4e7e54730a7c08a9).
- Alternative DSP handoff reference: [qebspil](https://github.com/stephan-gh/qebspil/tree/8e4d9e676a3b3afe136cda9b953a2139ff1a32d0). Its persistent running-DSP handoff requires OS takeover support and is not a drop-in replacement for the current Android path.
