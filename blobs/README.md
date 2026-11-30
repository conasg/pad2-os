# Proprietary OEM Blobs

This directory holds the proprietary Qualcomm/OnePlus firmware, UEFI drivers,
and sensor/camera profiles required to build and run Linux on the OnePlus Pad 2
(`caihong`, OPD2403EEA).

This repository intentionally ships `blobs/` empty (`.gitkeep` only — all
extracted files are gitignored). Populate it from your own tablet backup and
stock OxygenOS OTA using:

```bash
# 1. From Android (adb + root), capture a read-only backup & inventory:
bash scripts/extract/backup_partitions.sh /path/to/device-backup
bash scripts/extract/collect_inventory.sh /path/to/device-backup/inventory

# 2. Extract firmware, sensors, UEFI DXEs, and per-unit files into blobs/:
bash scripts/extract/extract-blobs.sh \
  --backup /path/to/device-backup \
  --ota /path/to/OPD2403EEA_16.0.5.1301_OTA.zip
```

| Directory | Contents | Source |
| --- | --- | --- |
| `blobs/firmware/` | ADSP, CDSP, Adreno GPU/GMU, Iris VPU, WCN7850 Wi-Fi/BT, NT36532 touch, AW88261 audio | `scripts/extract/extract-blobs.sh` |
| `blobs/uefi/` | Rebased stock Qualcomm UEFI DXE drivers | `scripts/extract/extract-blobs.sh` |
| `blobs/sensors/` | Stock ADSP SSC sensor configuration (`odm/`, `vendor/`) | `scripts/extract/extract-blobs.sh` |
| `blobs/camera/` | Optional CamX ISP/ANR firmware profiles (21 files) for hardware ISP offload | Device camera dump (optional) |
| `blobs/unit/` | Per-tablet private files (stock `boot.img`, BT/WLAN MAC, speaker/sensor cal) | `scripts/extract/extract-blobs.sh` (never committed) |
