# Proprietary OEM Blobs

This directory holds the proprietary Qualcomm/OnePlus firmware and UEFI drivers
required to build and run Linux on the OnePlus Pad 2 (`caihong`, OPD2403EEA).

During active development, runtime blobs are kept here for convenience. Public
releases intentionally ship this directory empty (`.gitkeep` only); run
`scripts/extract/` against your own tablet backup / stock OTA to populate it.

| Directory | Contents | Tracked in dev | Tracked in public release |
| --- | --- | --- | --- |
| `blobs/firmware/` | ADSP, CDSP, Adreno GPU/GMU, Iris VPU, WCN7850 Wi-Fi/BT, NT36532 touch, AW88261 audio | Yes | Empty (`.gitkeep`) |
| `blobs/uefi/` | Rebased stock Qualcomm UEFI DXE drivers | Yes | Empty (`.gitkeep`) |
| `blobs/camera/` | Stock camera ISP/ANR firmware profiles (21 files) | Yes | Empty (`.gitkeep`) |
| `blobs/sensors/` | Stock ADSP SSC sensor configuration (`odm/`, `vendor/`) | Yes | Empty (`.gitkeep`) |
| `blobs/unit/` | Per-tablet private files (stock `boot.img`, BT/WLAN MAC, speaker/sensor/AF cal) | **Never (gitignored)** | **Never (gitignored)** |
