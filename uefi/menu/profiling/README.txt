Timing-only comparison — offline, hardware-unqualified

This optional derivative records where our UEFI spends time before the menu.
It preserves v10's compressed native-loading path. It is separate from v12's
raw-loading comparison; combining both changes would obscure the comparison.
Neither image has been installed or tested on the tablet during this offline work.

Exact v13 artifact SHA256:
1631cc74249051fb2278e9bd90be092339823770f541efffb133913d024915e4

Reproduce both comparisons from the retained private v10 image:
  python3 build-offline-comparisons.py --baseline /absolute/path/to/v10.img \
      --output-dir /absolute/path/to/new-evidence-directory

Requires the same pinned local Docker builder/source volume as
../tools/reproduce-baseline.py. Builds v10 first and verifies its exact FD/shim,
then applies hash-checked timing changes to that disposable source copy. Uses no
network or device commands. Output includes both comparison images, manifests,
copied profiling sources, compiler/test logs and the retained work-volume name.
Linux/Android payloads are preserved, not rebuilt by this procedure.

Measurements and limits
- BootShim entry counter is passed in x3, preserved to initialized SEC data and
  published through a separate GUID HOB. Existing boot address/FDT HOB is unchanged.
- DXE dispatcher publishes a private configuration table backed by fixed-size
  static RAM. It records load/start/FV processing separately from diagnostic
  text rendering. Capacity is 256 operations; overflow is counted, never wrapped.
- Menu records entry, completion of its first framebuffer drawing/cache flush,
  and completion of button mapping. These are software boundaries, not panel
  scanout measurements or proof that a subsequent button read will succeed.
- Linux selection copies the bounded report into the existing padded Linux DTB
  at /chosen/caihong,uefi-profile-v1. Android returns through its unchanged native
  handoff and does not export the report or modify its original FDT.
- An open BDS start record is expected while its boot menu is running. Decoder
  labels it partial and excludes it from completed-driver ranking. Do not sum it
  with nested menu work. The snapshot excludes countdown/user selection time.
- Counters use cntvct_el0 with an ISB and compiler memory barrier. Frequency and
  chronological continuity are checked. Profiling adds some overhead. It does
  not measure native authentication/decompression before BootShim entry.

After a future successful Linux test, read-profile.py takes one local property
file and produces JSON. On Linux the input would normally be:
  /sys/firmware/devicetree/base/chosen/caihong,uefi-profile-v1
The script performs no remote connection and never controls the tablet.

Wire format v1
Little-endian private byte blob, not device-tree integer cells. Header is 104
bytes: Q signature, four I fields (version/capacity/count/dropped), then ten Q
fields (frequency, first dispatch, menu entry, first draw, button ready, shim,
SEC, total dispatcher trace ticks/calls, invalid pairing count). Each 64-byte
record contains GUID in EFI byte order, I phase/I closed, and five Q fields:
begin, end, trace-before, trace-after, EFI status. Unknown versions, bad lengths,
counter discontinuities and inconsistent accounting are rejected by the decoder.

Offline evidence under build/uefi-overnight-20261112/timing/
- build-final.log / build-clean-repeat.log and clean-repeat.txt
- module-diff.json: only SEC, DxeCore and BdsDxe changed among 77 PE/TE modules
- candidate/manifest.json and avb-packaging.txt
- native-layout-replay.json and native-chain-reference.txt
- shim-replay.json: full built shim relocation plus early SEC stores executed;
  timer reads stubbed, stopped before platform initialization
- fdt-export-test.json: small and full-capacity reports fit original DTB buffer
- test-profile / synthetic-profile.bin are HOST TEST artifacts, not measurements

Future hardware qualification remains separate: operator present, full-device
reset before the attempt, active slot checked, RAM-only boot, Linux selection,
capture report, then normal reset. A failed/uncertain boot ends that native
session; never automatically retry or change slots. See docs/SAFETY.md.
