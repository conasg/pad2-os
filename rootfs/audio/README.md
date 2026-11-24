# Speakers (six AW88261 amps, stock ADSP speaker protection)

All of this is **skrimix's work** from
[skrimix/pmaports-caihong](https://github.com/skrimix/pmaports-caihong/tree/opd2403-bringup)
(branch `opd2403-bringup`, head `2659c6cad818` on 2026-10-24), imported unchanged (except the WirePlumber note below).
Review: `docs/research/2026-10-24-skrimix-review.md` ("Audio").

| Here | From skrimix | Installed to |
|---|---|---|
| `topology/` (alsatplg source + 12 module configs) | `device/testing/firmware-oneplus-pineapple/caihong-topology.tar.gz` | built to `/lib/firmware/qcom/caihong/OnePlus-Pad-2-tplg.bin` (rootfs and initramfs) |
| `topology/caihong-topology.txt` | same dir, `caihong-topology.txt` | (notes) |
| `ucm2/Qualcomm/caihong/caihong.conf`, `HiFi.conf` | `device/testing/device-oneplus-pineapple/` | `/usr/share/alsa/ucm2/Qualcomm/caihong/` + `conf.d/caihong/caihong.conf` symlink |
| `wireplumber/52-oneplus-pineapple.conf` (default sink volume -30 dB; we added the global `wireplumber.settings` form, the only one trixie's WirePlumber 0.5.8 reads) | same | `/etc/wireplumber/wireplumber.conf.d/` |
| `linux/patches/1012`-`1020` | `device/testing/linux-oneplus-pineapple/0028`-`0040` (not 0029: the DT part is already in RubyLegend's 0001) | kernel, `CONFIG_SND_SOC_CAIHONG=y` |

Firmware that is not in this directory (`tools/collect-firmware.sh` puts it in place):

- `aw882xx_acf.bin`: the stock AW88261 profiles, from the device backup
  (`inventory/firmware/odm_firmware/`, identical to skrimix's copy: sha512 `4bd75f4f…`).
  To `/lib/firmware/qcom/sm8650/oneplus/caihong/` in the rootfs and the initramfs.
- `aw_cali.bin`: **this unit's** factory speaker calibration (40 bytes: four right-aligned
  ten-digit milliohm records, RE of amps 0-3; the driver rejects anything outside
  4-30 ohm and keeps the speakers muted without it). Extracted offline with `debugfs`
  from a copy of the backup's `partitions/persist.img` (`/media/aw_cali.bin`; persist is
  never mounted or written). Per-unit data, so it lives in `build/unit/` (not in git);
  `linux/build-rootfs.sh` installs it to `/lib/firmware/qcom/caihong/aw_cali.bin`.
  This unit: 7057, 7076, 7320, 7286 mOhm.

## Why the firmware is in the initramfs too

The ADSP boots from the initramfs, and the sound drivers are built in: the AW88261s
request `aw882xx_acf.bin` at I2C probe and q6apm requests the topology
(`qcom/<card driver>/<card name>-tplg.bin` = `qcom/caihong/OnePlus-Pad-2-tplg.bin`) when
the card binds, both before the root filesystem is mounted. `aw_cali.bin` is read when a
PCM is first opened, so the rootfs copy is enough.

## Topology provenance

The archive downloaded from skrimix's repo matches the git tree (blob
`30af570efd04b20810f5f5f8f48163f3f77ebfbe`) and his APKBUILD's sha512 (`206dd4dd…`).
`topology.conf` is AudioReach (Linaro) m4 output plus the Caihong secondary-TDM backend;
`data/*.bin` are ALSA topology vendor arrays: AudioReach tokens (instance IDs, module IDs,
links; skrimix's) and one module-config array (`SND_SOC_AR_TPLG_MODULE_CFG_TYPE`) of APM
parameters.

Check (`python3 -I tools/tplg_provenance.py <stock acdb_cal.acdb> topology/data/*.bin`,
OxygenOS 16.0.5.1301 `odm/etc/acdbdata/acdb_cal.acdb`, sha256 `4f7be93a…c5ecf1`): **every
parameter payload occurs byte for byte in our own stock ACDB**, 32098 of 32098 bytes in
entries of 16 bytes or more. The large ones are unique matches: the speaker-protection
module 0x42ce (four 6224-byte parameters) and the RX tuning 0x4322 (6680 bytes). The
4- and 8-byte entries (enables, small flags) also occur, but are too short to prove
anything. The topology carries no data that is not OnePlus's own; per the notes, skrimix
dropped the measured RE records that would have been appended to 0x42ce (the driver sends
RE from `aw_cali.bin` instead).

`alsatplg` 1.2.14 (Debian trixie `alsa-utils`) builds it with one notice,
`undefined sink widget/stream 'Secondary TDM0 Playback'` (a DAI stream name, created by
the kernel, not a widget in the file). Output: 43336 bytes, sha256 `70b5a64b…26a5`.

Build by hand:

```
docker run --rm --platform linux/arm64 -v "$PWD/linux/audio/topology:/src:ro" -v "$PWD/build:/out" \
  debian:trixie sh -c 'apt-get update -qq && apt-get install -y -qq alsa-utils >/dev/null &&
  cd /src && ALSA_CONFIG_TPLG=/src alsatplg -c topology.conf -o /out/OnePlus-Pad-2-tplg.bin'
```

## Behaviour (from the driver)

Amps start muted. On the first open, the driver loads `aw_cali.bin` and sends RE for amps
0-3 plus rotation 0 to the protection module, then unmutes. The two "high" amps (5/6) have
no factory RE and get only the peak-current limit and gain floor. VBAT-dependent ipeak,
attenuation and vmax are polled every 5 s; any amp fault mutes all six. Mixer:
`Speaker Playback Volume` 0-90 (driver default 60), `Speaker Monitor Status`. One
stereo 48 kHz S16 PCM (`hw:OnePlusPad2,0`, the topology's MultiMedia1). No microphones,
no headset path, no rotation swap yet.
