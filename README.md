# OnePlus Pad 2 Linux (`pad2-os`)

Clean, reproducible platform repository for mainline Debian + GNOME on the
OnePlus Pad 2 (`caihong`, OPD2403EEA). The patched Linux 7.3 kernel lives in the
companion repository `pad2-linux` (pinned in [`kernel.lock`](kernel.lock)).

> **Read [`docs/SAFETY.md`](docs/SAFETY.md) and [`docs/ARB.md`](docs/ARB.md) before touching a tablet.**

## Layout

| Directory | Purpose |
| --- | --- |
| `blobs/` | Runtime/build OEM firmware & DXEs (empty + `.gitkeep` in public releases; populated by `scripts/extract/`) |
| `uefi/` | UEFI Shelf boot menu (fast-start, USB hot-plug, stock UFS, DXE shims, host tests) |
| `gnome/` | GNOME Settings, GNOME Power/ScreenShield, Mutter desktop VRR, and panel-corners extension |
| `camera/` | Userspace hardware ISP/AF stack (`libcamera`, PipeWire SPA, tuning) |
| `apps/` | GUI apps installed on the tablet (`caihong-camera`, `caihong-monitor`, `tablet-settings`) |
| `cli/` | CLI tools & system daemons (`caihong-boot`, `caihong-crash`, `caihong-powerkey`, `caihong-sensors`, `caihong-shell-back`) |
| `packages/` | Distro package overrides (`gstreamer-good` HDR) |
| `rootfs/` | Debian Trixie rootfs assembly, audio UCM/topology, sleep/tuned/udev/modprobe configs, shutdown hooks |
| `scripts/` | Host orchestration: `extract/`, `build/`, `install/`, `lib/` |
| `docs/` | [`SAFETY.md`](docs/SAFETY.md), [`ARB.md`](docs/ARB.md), [`INSTALL.md`](docs/INSTALL.md), [`ARCHITECTURE.md`](docs/ARCHITECTURE.md), [`HARDWARE.md`](docs/HARDWARE.md), [`TODO.md`](docs/TODO.md), bootloader & UKI specs |
