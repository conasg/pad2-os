# caihong-monitor

A live engineering view of the tablet under mainline Linux. It is one Python
file using GTK 4 and cairo; it needs `python3-gi` and `python3-gi-cairo`. It only
reads: it never writes to sysfs or debugfs.

```
caihong-monitor [--interval MS] [--log FILE.csv]
```

The toolbar has:
- Pause.
- The sample interval: 250 ms to 5 s, default 1 s.
- The chart window: 30 s to 15 min.
- CSV log: every numeric value, one row per sample, written to the invoking user's home.

## Install

`GNOME=1 linux/build-rootfs.sh` installs it. On a running image:

```
scp -r tools/caihong-monitor root@172.16.42.1:/tmp/ && ssh root@172.16.42.1 sh /tmp/caihong-monitor/install.sh
```

`install.sh` adds:
- `/usr/local/bin/caihong-monitor`
- a desktop entry ("caihong-monitor" in the app grid)
- a sudoers rule that lets `pad` run this one program as root, keeping the Wayland variables

The desktop entry starts it as root through that rule, and falls back to running unprivileged.

As `pad` it can already read DRM, vblank and evdev, because `pad` is in `video` and `input`. Root adds the debugfs parts: DPU state, `qcom_stats`, DDR residency and the Raw dumps.

## Tabs and sources

| Tab | What | Source |
|---|---|---|
| Overview | summary and five charts | everything below |
| Power | battery V/I/P, OCV, V−OCV, C-rate, charge, energy, internal R and I²R loss, SoH, firmware TTF/TTE; USB input V/I/limit/power; system power ≈ input − battery; raw uevents | `qcom-battmgr-{bat,usb,wls}` |
| CPU/GPU/DDR | per-policy cur/hw/avg frequency against hw max with the scaling limits marked, governor, transitions/s; per-CPU utilisation and cpuidle residency; GPU frequency/target/OPPs and busy %, with per-client GPU time; UFS devfreq; DDR frequency residency; load, PSI | cpufreq, `/proc/stat`, cpuidle, devfreq, DRM fdinfo (`drm-engine-gpu`), `qcom_stats/ddr_stats` |
| Thermal | all 46 zones as bars, group maxima charts, cooling-device states | thermal class, ath12k hwmon |
| Display | active mode and full timings (porches, line/frame time), every connector mode, measured vblank rate and jitter (opt-in), msm commit rate, DPU core clock, planes, backlight, `msm.dpu_seamless_vfp` | `DRM_IOCTL_MODE_GETCRTC/GETCONNECTOR`, `DRM_IOCTL_WAIT_VBLANK`, `dri/1` debugfs, backlight class |
| Touch/Input | live contacts on the raw panel coordinate plane with trails; per-slot id, position, major, pressure; report rate and frame interval; abs ranges of every evdev node; key and switch event log | `/dev/input/event*` (passive, no grab) |
| USB | Type-C roles, orientation, PD/Type-C revisions, partner, PDOs (if UCSI publishes any), UCSI supply, battmgr charger type, UDC state and speed, gadget functions, usb0 traffic | typec, usb_power_delivery, udc, configfs |
| Qualcomm | soc0 identity, remoteprocs, subsystem sleep % (APSS/ADSP/CDSP/CX/AOSS/DDR), top interrupts/s | `qcom_stats`, remoteproc, `/proc/interrupts` |
| Net | `iw link` (BSSID, frequency, signal, MCS/NSS/bitrates), throughput | iw, `/proc/net/dev` |
| System | kernel, cmdline, memory, power profile, suspend stats | procfs, PowerProfiles D-Bus |
| Raw | DPU atomic state, crtc status, GPU status, non-zero interconnect votes, regulators, enabled clocks, `ddr_stats`, interrupts, wakeup sources, cpufreq time-in-state | debugfs, procfs |

## Measurement caveats

**Reads cost power.** Each sample reads the battmgr supplies. Those are glink round trips to the ADSP, about 30–90 ms per sample, so sampling runs off the UI thread. For power measurements:
- Use an interval of 2 s or more.
- Remember that the monitor's own redraws keep GNOME (and so the refresh-rate policy) awake.

The vblank meter keeps the vblank interrupt on, so it is off until ticked.

**What the numbers mean:**
- **Battery current** is positive while charging.
- **System power** is the USB input power minus the battery power. It is only meaningful once the averaged battery current has settled (20–30 s after a change).
- **Subsystem sleep %** comes from the change in `Accumulated Duration` (19.2 MHz QTimer ticks) over the interval. A subsystem asleep through a whole interval shows 100 % and is tagged `[asleep]`, because the counter only advances on exit.
- **DDR "weighted"** is the average of the frequencies, weighted by the residency change over the interval. "Top" is the frequency with the most residency.
- **GPU busy** is the change in the summed `drm-engine-gpu` time across DRM clients. It covers clients whose fds the monitor can read, so all of them only as root.
