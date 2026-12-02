# OnePlus Pad 2 UEFI Shelf Bootloader (`caihong`)

**100% open-source, zero-blob, SKU-agnostic UEFI bootloader** for the OnePlus Pad 2 (`OPD2403`, SM8650P).

- **0 proprietary Qualcomm DXEs** — boots purely on upstream EDK2 + Project Mu / SiliciumPkg
- **0 binary shims** and **0 ADSP firmware bundle**
- **0 OxygenOS version or SKU lock-in** — works across 8/12/16 GB RAM, 128/256/512 GB UFS, and any OxygenOS version (EEA/IN/NA/CN); users only supply their own `stock-boot.img` for native OxygenOS handoff

## Layout

| Path | Purpose |
| --- | --- |
| `build.py` | Single-pass offline Docker builder (`scripts/build/build-uefi.sh` wrapper). Compiles open-source `SILICIUM_UEFI.fd-bootshim` and packages an AVB-signed Android boot v4 image (`PAD2EFI3`). |
| `run-tests.sh` | Runs all offline host C (ASan+UBSan) and Python unit tests (`9/9`). |
| `src/menu/` | Canonical Shelf UI, OS handoff, raw SPMI buttons & reboot reason, native `allow_kpoc` shutdown, SKU-agnostic storage discovery, self-contained SHA-256 (`Pad2Sha256.h`). |
| `src/storage/` | Open-source SM8650 UFSHCI + `apps_smmu` host controller (`Pad2UfsHc.h`), strict mirrored-GPT validator (`Pad2Gpt.h`), dual-slot `BOOT0.BIN`/`BOOT1.BIN` boot-entry store + `boot-store-tool.c`. |
| `mu/` | Zero-blob Mu-Silicium Docker volume setup (`make-mu-tree.sh`), `caihongPkg/` (`FdtRamManagerLib`, `Pad2SmBiosTableLib`, zero-Qcom-DXE `APRIORI`/`DXE`, GCC+UFS `MemoryMapLib`), `Sec/`, upstream patches, and seed sources. |
| `boot/` | UKI builder/verifier (`build-standard-uki.py`, `verify-uki.py`), initramfs `init`, `linux-cmdline.txt`, boot-entry manager (`managed-entries.py`), and Android boot v4 + AVB packagers (`make-container.py`, `prepare-external-image.py`, `package-install.py`). |
| `tests/` | Offline host C (ASan+UBSan) and Python unit tests for the menu policy, SHA-256, UFS doorbell write guard & FDT RAM subtraction, and boot-entry store. |
| `docker/` | Pinned Ubuntu 24.04 + LLVM/Clang 18 builder `Dockerfile`. |

## Architecture Highlights

1. **Open-source SM8650 UFS 4.0 + `apps_smmu` (`src/storage/Pad2UfsHc.h`)**:
   - Clears `GCC_UFS_PHY_AHB_CLK` `HW_CTL` so UFSHCI MMIO (`0x01D84000`) is accessible.
   - Configures a single `apps_smmu` (`0x15000000`) bypass SMR for UFS SID `0x60` (matching mainline Linux `arm-smmu-qcom.c`, leaving Display MDSS `SMR[4]` untouched).
   - Wakes UFS 4.0 from ABL's `ExitBootServices` PowerDown state (`0x33` → `0x11` Active) via SCSI `START STOP UNIT` on `WLUN 0xD0`, then binds standard upstream EDK2 `UfsPassThruDxe` → `ScsiBusDxe` → `ScsiDiskDxe` → `DiskIoDxe` → `PartitionDxe` → `Fat`.
   - Enforces a **hardware-level doorbell write guard** (every LUN stays read-only except the single validated 4 KiB `allow_kpoc` block inside `oplusreserve1` during explicit **Shut down**).
   - Quiesces UFSHCI, disconnects `apps_smmu` `SMR[106]`, and restores `GCC AHB HW_CTL` cleanly at `EVT_SIGNAL_EXIT_BOOT_SERVICES` before Linux or OxygenOS starts.
2. **Open-source FDT DRAM Discovery (`mu/caihongPkg/Library/FdtRamManagerLib/`)**:
   - Reads `/memory`, `/memreserve/`, and `no-map` `/reserved-memory` directly from ABL's saved FDT (no Qualcomm `EnvDxe`), working automatically across 8 GB, 12 GB, and 16 GB Pad 2 variants.
3. **Open-source SMBIOS (`mu/caihongPkg/Library/Pad2SmBiosTableLib/`)**:
   - Publishes `OnePlus` / `Pad 2` / `OPD2403` / `SM8650P` / `LPDDR5X` without Qualcomm `ClockDxe`/`ChipInfoDxe`/`DDRInfoDxe`.

## Building

Only your device's stock `boot.img` (any OnePlus Pad 2 SKU / OxygenOS version) is required for native OxygenOS handoff:

```bash
python3 uefi/build.py --stock /path/to/stock-boot.img --force
```

Outputs land in `out/uefi/shelf/candidate/pad2-uefi-shelf-avb.img` along with `out/uefi/shelf/build-manifest.json`.

**Always RAM-boot first** (`fastboot boot`, over USB 2.0) before ever flashing `boot_b`:

```bash
fastboot boot out/uefi/shelf/candidate/pad2-uefi-shelf-avb.img
```

## Testing

```bash
bash uefi/run-tests.sh
```
