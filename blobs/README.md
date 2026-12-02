# Proprietary OEM Blobs

This directory holds the proprietary Qualcomm/OnePlus runtime firmware and
sensor/camera profiles required to run Linux on the OnePlus Pad 2 (`caihong`,
`OPD2403`).

> **Note:** The open-source UEFI Shelf bootloader (`uefi/`) requires **zero**
> Qualcomm DXE blobs — only your own `stock-boot.img` wrapper (`blobs/unit/stock-boot.img`).

This repository intentionally ships `blobs/` empty (`.gitkeep` only — all
extracted files are gitignored and never committed). Populate it from your own
tablet backup and matching stock OxygenOS OTA using:

```bash
# 1. From Android (root adb), capture a read-only backup & inventory:
bash scripts/extract/backup_partitions.sh /path/to/device-backup
bash scripts/extract/collect_inventory.sh /path/to/device-backup/inventory

# 2. Extract runtime firmware, sensors, and per-unit files into blobs/:
bash scripts/extract/extract-blobs.sh \
  --backup /path/to/device-backup \
  --ota /path/to/stock-oxygenos-ota.zip \
  --wlan-mac aa:bb:cc:dd:ee:ff
```

| Directory | Contents | Source |
| --- | --- | --- |
| `blobs/firmware/` | ADSP, CDSP, Adreno GPU/GMU, Iris VPU, WCN7850 Wi-Fi/BT, NT36532 touch, AW88261 audio, Camera ICP/BPS | `scripts/extract/extract-blobs.sh` |
| `blobs/sensors/` | Stock ADSP SSC sensor configuration (`odm/`, `vendor/`) | `scripts/extract/extract-blobs.sh` |
| `blobs/camera/` | Optional CamX ISP/ANR profiles for hardware ISP offload | Device camera dump (optional) |
| `blobs/unit/` | Per-tablet private files (`stock-boot.img`, BT/WLAN MAC, speaker/sensor cal) | `scripts/extract/extract-blobs.sh` (never committed) |
