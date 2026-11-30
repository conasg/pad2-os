# OnePlus Pad 2 (`caihong`) UEFI Bootloader (`d20`)

Self-contained source build for the OnePlus Pad 2 dual-boot UEFI Shelf menu:
boots ARM64 Unified Kernel Images (UKIs) from the Linux ESP, preserves native
OxygenOS handoff, supports USB host booting, and handles clean ADSP/PMIC
shutdown — built entirely from source + pinned stock blobs inside Docker.

> Read [`docs/SAFETY.md`](../docs/SAFETY.md) before testing or flashing any
> UEFI image. Every change must be RAM-booted (`fastboot boot`) before touching
> `boot_b`.

## Directory Layout

| Path | Purpose |
| --- | --- |
| `build.py` | End-to-end offline builder (`scripts/build/build-uefi.sh` wrapper). Packs the 60 ADSP firmware segments, builds the 5 Qualcomm DXE shims + 6 standard EDK2 drivers + `d20` Shelf firmware in Docker, and packages an AVB-signed Android boot v4 image (`PAD2EFI3`). |
| `src/menu/` | Canonical `d20` Shelf menu C sources (`Pad2RamBoot.c`, `Pad2ManagedMenu.h`, `Pad2StorageProbe.h`, `Pad2PowerActions.h`, `Pad2MenuRender.h`, `Pad2MenuPolicy.h`, `Pad2Payload.h`, `Pad2Sha256.h`, `Pad2ShelfIcons.h`, `Pad2KpocFlag.h`, `Pad2RebootReason.h`). |
| `src/storage/` | Dual-slot CRC-protected boot-entry store (`BOOT0.BIN`/`BOOT1.BIN`), GPT parser, external Linux file loader, and userspace `boot-store-tool.c`. |
| `src/usb/` | On-demand USB host stack, power session management, DSP stop policy, and USB boot audit. |
| `src/shutdown/` | ADSP/VCS/GLink/PMIC shutdown notification and on-demand firmware loading. |
| `shims/` | Binary shims compiled against stock OxygenOS `16.0.5.1301` Qualcomm DXEs (`UFSDxe`, `VcsDxe`, `GLinkDxe`, `PmicGlinkDxe`, `XhciPciEmulationDxe`, `PILProxyDxe`) plus the 3 Mu-Silicium Pass-1/Pass-2 source patchers. |
| `mu/` | Upstream Mu-Silicium volume setup (`make-mu-tree.sh`), verification pins (`mu-sources.json`), platform package (`caihongPkg/`), SEC stage (`Sec/`), basecore additions, and baseline seed files. |
| `boot/` | Linux/UKI packaging tools and assets (`linux-cmdline.txt`, initramfs `init`, `build-linux-files.sh`, `build-standard-uki.py`, `verify-uki.py`, `managed-entries.py`, `make-container.py`, `prepare-external-image.py`). |
| `tests/` | Curated host C + Python (ASan/UBSan) unit tests covering menu policy, SHA-256, boot-entry store mutations, USB DMA/path/power protocol, and shutdown delivery. |
| `docker/` | Pinned Ubuntu 24.04 + `clang-18` + `ld.lld-18` build container. |
| `rebase_binaries.py` | Stock UEFI DXE extraction/rebase helper used by `scripts/extract/extract-blobs.sh`. |
| `run-tests.sh` | Single-command runner for all offline UEFI + `caihong-boot` host tests. |

## Firmware Pin Requirement (`OPD2403EEA 16.0.5.1301`)

`build.py` SHA-256 verifies all 12 stock DXEs under `blobs/uefi/QcomPkg/Drivers/`
before building because the 5 Qualcomm DXE shims in `shims/` hook fixed binary
RVAs from `OPD2403EEA_16.0.5.1301`. Populate `blobs/` first via
`scripts/extract/extract-blobs.sh` (see [`docs/INSTALL.md`](../docs/INSTALL.md)).

## Building & Testing

```bash
# Run all 14 offline host C/Python unit tests (with ASan + UBSan)
bash uefi/run-tests.sh

# Build the d20 UEFI boot image offline in Docker
python3 uefi/build.py --stock /path/to/stock-1301-boot.img --force
```

Outputs land in `out/uefi/d20/candidate/pad2-uefi-d20-avb.img` along with
`out/uefi/d20/build-manifest.json` recording SHA-256 digests of every stage.
