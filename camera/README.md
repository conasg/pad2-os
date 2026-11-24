# OnePlus Pad 2 camera integration

**November 8 source consolidation:** the maintained clean-build recipes are in
[`repro/README.md`](../../repro/README.md). Complete base/AF libcamera patches,
package/application inputs, native kernel driver and its ABI headers now live
in Git. References to investigation directories below describe historical
qualification and provenance; they are not prerequisites for those clean builds.

The practical camera/autofocus milestone passed owner review on November 2, 2026. The device-specific package, quiet RAM image, sources and acceptance are in `build/camera-autofocus-acceptance-20261102/release/caihong-camera-20261102/`. Quiet continuous autofocus, near/far/scene tracking and clean reopen passed. Full Android-internal parity and persistent deployment are separate follow-ups; low-power sleep/wake remains a platform limitation. See the bundle README and current [camera checklist](../../docs/CAMERA-TODO.md).

This is an integration candidate, not a published portable installer. The current
qualified test is kernel125 (`7.3.0-camerapm`) with package0.1~20261031.8. The
current acceptance list is [CAMERA-TODO.md](../../docs/CAMERA-TODO.md), including
remaining actual sleep/wake, deployment, audio, EIS and temporal-NR work.

## Runtime contract

The application uses standard libcamera controls and NV12. The hardware backend
owns sensor/IFE/IPE/BPS requests, DMA lifetimes and applied metadata. Clients do
not need private transport formats. Preview uses EGL/OpenGL on FD750; video uses
Iris H264 with the documented surface-layout copy; native JPEG encoding is CPU.

The installed prefix is `/opt/caihong-camera`. The desktop entry launches
`/opt/caihong-camera/bin/caihong-camera`; another ordinary client can be launched
through `/opt/caihong-camera/bin/caihong-camera-run COMMAND...`. The wrapper sets
the pinned libcamera and backend environment without replacing system libraries.

`runtime/configure_runtime.py` runs before desktop sessions. On the explicitly
qualified kernel it validates the13 profile hashes/conflicts, adds only missing
image-free video profiles, explicitly loads matching ICP/BPS modules, waits for
the converter and publishes `/run/caihong-camera/desktop.env`. Ordinary PipeWire
and WirePlumber read this optional file. Legacy boots keep original defaults and
the exploratory ISP module blacklist; no service starts camera preview on its own.

The package does not contain a boot installer. Neither installing it nor building
it authorizes any partition write. Follow [SAFETY.md](../../docs/SAFETY.md).

## Reproducing the current private candidate

The exact recipe/input map is retained under
`build/camera-completion-20261031/repro/`, and the clean kernel source/artifact
map under `build/camera-pm-guard-20261031/`. These paths are evidence inputs pending
portable release consolidation; do not copy a whole investigation tree to a
fresh tablet and call it a reproducible public installation.

Userspace base is Osilvfe/libcamera66fe661, archive SHA256
`be67a2c5b5f78c42edd1642313af3baabca2ab629cfad615b6740d5cdc35a744`.
`repro/apply-libcamera.py` verifies the base, applies the cumulative patch with
zero fuzz and verifies all68 changed/added file hashes. A fresh ARM64 build uses
`repro/build-libcamera.sh`, the retained Debian-trixie builder recipe and
`--prefix=/opt/caihong-camera`. The tested Python binding is Debian's matching
0.7.2 binding; all205 required control symbols import. Other binding ABIs require
an independently matched build/import check, not a version-string assumption.

`build-camera-bundle.py` assembles a libcamera DESTDIR and hash-pinned artifact
manifest into an unused output directory. It validates every input before
writing the candidate and produces installed checksums and sanitized provenance.
Package assembly is `dpkg-deb --build --root-owner-group OUTPUT PACKAGE.deb`
in the ARM64 Debian builder. It does not contact a device. The retained package8
passes installed checksums, all5 video modes, native stills, manual/automatic
widgets, clean-start discovery and bounded sleep/recovery acceptance.

The kernel's full cleaned, patched source archive SHA256 is
`1e666a6c16f7922a786e45db91d5adc53b55e852d72e9fa2e23a90207b9f40ce`.
It contains the exact configuration and IRQ-retirement/system-sleep changes.
`camera-pm-guard-20261031/build-clean.sh` records LLVM ARM64 Image/modules build,
version125, fixed build timestamp and matching external ICP/BPS compilation.
Preserve config, timestamp, native module source and ABI headers; check every
imported symbol CRC and BTF against that exact vmlinux. Do not mix88 disk modules
with125. The test initramfs shadows the existing modules parent with tmpfs before
switch_root; reset discards the overlay and preserves the original disk tree.

The qualified boot image (selector era; that packaging is retired) combined the retained exact selector/DTB/stock image,
Image and RAM module initramfs using `tools/chboot.py build`. Its metadata uses
Linux default, timeout3, `--abl-fixups none`, and the saved qualified cmdline.
Its SHA256 is
`9ee53d75209c3705659d4ac641c75de69422e8447ec813840487550477d0b912`.
Embedded components and byte-exact restored stock image are checked separately.
This exact image is tested with fastboot RAM boot, never flashed by a build script.

## Firmware/tuning provenance and sharing

Current native calibration comes from this device's original Android captures;
video profiles contain commands/tables, not scene pixels. Front/rear models and
striping layouts differ and must not be interchanged. See
[stock provenance](stock/README.md),
[front/720 Android references](../../docs/research/2026-10-31-camera-front-pix.md)
and [colour contract](../../docs/research/2026-10-29-camera-colour-contract.md).

Before a public release, consolidate the exact stock-extraction/generation tools
and source identities into a self-contained recipe, check redistribution rights,
and reproduce profiles from a fresh extraction. The existing Android observers,
portable interpolation/packing proofs and matched-input tests are evidence, not
a completed one-command extraction tool. Do not redistribute captured photos,
private dumps or another tablet's calibration as universal firmware.

## Qualification and rollback

Require Charging/Full, at least30% battery and below40°C before device tests.
Check the actual active test PID before starting capture. All-mode acceptance
must include public metadata/source/ACK matching, full media decoding and strict
halt/drain/FIFO/pipeline/runtime-PM release, not just a displayed FPS counter.

A real sleep test needs an agreed physical wake action. The devices-only PM test
returns automatically before low-power entry and does not establish full sleep.
Keep RTC/alarm read-only. See [sleep evidence](../../docs/research/2026-10-31-camera-sleep.md).

After test batches restore stable88 by the saved RAM image, original398 disk
module hashes/native profiles/services/front preference; close preview when idle.
Remove only the13 hash-exact profiles created by the test and its runtime env.
A boot partition backup is private to this tablet. First persistent boot write
needs its explicit informed owner approval and a reviewed rollback command;
never change slot, GPT, boot-chain partitions or firmware to install this camera.
