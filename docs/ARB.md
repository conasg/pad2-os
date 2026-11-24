# Anti-rollback (ARB) on this tablet

ARB is the one mistake no other safeguard in `SAFETY.md` can undo. Everything
else on this device fails somewhere you can still reach fastboot; an ARB
mismatch fails *before* fastboot exists. This page is the authoritative
explanation; `SAFETY.md` rule 5 is the short form, and `REVERT.md` section D
holds the measurements.

## The mechanism, exactly

Every OEM-signed firmware image carries an **anti-rollback version** in its
signed OEM metadata block — the same block whose SHA-384 hash table and OEM
signature `tools/revert-check.py mbn-verify` checks (it prints the field as
`arb`). On the SoC there is a matching **monotonic counter in QFPROM fuses**,
per image class.

Two rules follow, and all of the forum folklore is a consequence of them:

1. If `image_arb < fuse`, PBL/XBL refuses to load the image. This happens
   before ABL, before fastboot, before USB enumerates — nothing is left but
   EDL. This is the "hard brick" the 4PDA thread is about.
2. If `image_arb > fuse`, the fuse is raised to the image's value once that
   chain boots successfully. **One-way. No reset, no unlock, no EDL undoes it.**

ARB is therefore not a check to satisfy or bypass. It is a ratchet, and the
only safe move is not to turn it.

## This unit is at 0

Measured: `tools/revert-check.py mbn-verify` over the slot-a backup images,
2026-10-24 — **both slots read `arb 0`, with `xbl_config` at 1**
(`REVERT.md` section D). Nothing raised them between the 702 and 1301
firmware.

Proved, which is stronger than the reading: slot b's 702 chain is an ARB0
chain and it boots this tablet every day. By rule 1 that is impossible if the
fuse were ≥ 1, so the fuse is 0 (and ≤ 1 for the `xbl_config` class).

Two caveats worth keeping in mind. The counters are per image class, so "ARB0"
is shorthand for "0 across the classes present in the images we have dumped, 1
for `xbl_config`". And an image's metadata value is evidence about the fuse,
not the fuse itself — the boot-every-day argument is what closes that gap.

## So the hazard here is the opposite of the forums'

The bricked tablets in the 4PDA thread were **on** ARB1 and were flashed
*down*. This unit is at 0, so the danger is **fusing a higher value**: that
would permanently strand slot b's 702 chain, the 1301 OS, and every ARB0
LineageOS build — it would destroy this project's baseline rather than save
it. Per 4PDA, ARB1 arrives with OxygenOS/ColorOS 16.0.3.501 and above.

Consequences:

- The `16.0.3.501` / `16.0.5.701` `Project_ID-23978` QFIL packages are
  **archive-only, never flash**. They are the correct recovery package for an
  already-ARB1 tablet and the wrong thing to put on this one.
- Official OTAs are the normal way the fuse gets raised, which is one more
  reason they stay a separate owner decision each time (`REVERT.md` section G).
- Build numbers are not the criterion. **The `arb` field is.** Read it out of
  the package's own signed images before deciding anything.

## The ARB field cannot be edited, and unlocking does not help

The two verification systems on this device get conflated constantly. They are
separate:

| | Covers | Enforced by | Unlock relaxes it? |
| --- | --- | --- | --- |
| **AVB** (Android Verified Boot) | `boot`, `init_boot`, `vendor_boot`, `dtbo`, `vbmeta*`, `super` | ABL | **Yes** — this is why RAM boot and custom kernels work here |
| **Qualcomm secure boot** | `xbl`, `tz`, `hyp`, `aop`, `devcfg`, `abl` itself | PBL and XBL, against an OEM root-key hash in fuses | **No. There is no unlock for it** (`getvar secure: yes`) |

The ARB field lives in the second category, inside signed metadata covered by
the hash table and the OEM ECDSA signature. Change the number and the
signature fails; re-signing needs OnePlus's private key. The leaked EDL files
contain no signing key and could not. Nothing short of a PBL vulnerability
changes this, so **"patch the update down to ARB0 before flashing" is not
available.**

## How to take a future Android release without touching ARB

ARB only lives in firmware images, and this tablet already runs **slot b's 702
firmware with the 1301 OS** — OS and firmware move independently here. So the
ARB-safe path is to write only the OS-side partitions of a new release and
skip every firmware partition. No firmware write, no ARB exposure.

Limits to state honestly:

- A much newer OS on much older firmware eventually will not boot. One major
  version of headroom is proven on this unit; more is not.
- OPLUS full OTAs rewrite the whole inactive slot, firmware included, by
  design. Taking an OS-only subset means hand-assembling from `payload.bin`
  rather than sideloading — `REVERT.md` section G covers this.

**Custom ROMs do not raise ARB.** A LineageOS or crDroid zip carries no
firmware. The forums associate them with ARB1 because the install instructions
tell you to flash the newest stock firmware first, and LineageOS's own
`caihong` `fw_update` page points at the latest full stock ROM — which today
is a 16.0.3.501+ ARB1 package. **That step fuses the ratchet, not the ROM.**
Skip it, stay on the 702 firmware, and ARB0 LineageOS is fine. This is very
likely what happened to the OPD2404 owner in 4PDA post #585.

## What EDL does and does not change

See `SAFETY.md` → "The 4PDA recovery path" for what is in `EDL Keys/`.

Firehose writes raw sectors and does not verify the payload — PBL verifies only
the programmer. So a corrupted `xbl`, `abl`, `tz`, `uefivarstore`, `devinfo`,
or a damaged GPT on sdb–sdf is recoverable in principle, which covers most of
rule 0's list.

What EDL cannot repair, ever: **a raised ARB fuse.** Also: anything at all if
the unit will not enter EDL; UFS provisioning damage (firehose *can*
re-provision, and that is the one operation most able to destroy the storage
device permanently); and any partition for which no image is held.

So EDL widens the recoverable set but leaves the ARB ratchet exactly where it
was. The rules in `SAFETY.md` are unchanged until the attach test below has
been done and an ARB-matched package is in hand.

## Verification procedure

### Reading ARB out of any candidate package

```bash
python3 -I caihong-boot/tools/revert-check.py mbn-verify DIR/xbl_a.img DIR/tz_a.img ...
```

For each image it prints segment-hash status, the `arb` value, OEM signature
status, chain status and the root hash. What to require of a package before it
is trusted:

- **`arb 0`** on every image (1 is expected for `xbl_config`), matching this
  unit.
- **`chain OK`** and **`root c785747dff01f3f8`** — the same OnePlus root as
  both slots' images, which this unit's fuses accept every day. A different
  root means a different OEM or a different device; stop there.
- **`segments OK`** — the image is intact and not repacked.
- `sig n/a (double-signed)` is **normal and not a failure**: the double-signed
  images (`xbl`, `tz`, `hyp`, `aop`, `keymaster`, …) use a signed layout this
  tool does not reproduce, and stock slot-a and slot-b images give the same
  result. Only `sig FAIL` is a finding.

Run on `EDL Keys/` (2026-10-28), all five nested images come back
`segments OK`, `chain OK`, `root c785747dff01f3f8`, `arb 0` (one at 1). That is
the root this tablet's fuses already trust, which is the most encouraging
single fact about the loader so far — though it is not proof PBL will accept
it, since acceptance also depends on the fused key-hash slot in use.

### The attach test, before relying on EDL for anything

Read-only, writes nothing, fuses nothing:

1. `adb reboot edl` (or the key combination) — both work on this unit; USB
   shows `05c6:9008`.
2. Upload the programmer over Sahara.
3. Issue a read-only firehose operation — read the GPT, or peek a few sectors.

Either it attaches or PBL refuses it; a refusal is harmless and the tablet
resets to normal boot after about a minute with nothing talking to it. Until
this is done, treat the loader as unproven, as Anrehon's own PK_HASH caveat
implies.

## Package inventory

| Package | ARB | Status |
| --- | --- | --- |
| `OPD2403EEA_16.0.5.1301(EX01)_REVERT.zip` (backup drive) | 0 | The baseline. Full payload, used by `REVERT.md`. |
| Slot-a and slot-b partition dumps (`partitions/`) | 0 | mbn-verified, `REVERT.md` section D. |
| `14.1.0.229EX01` GDPR / EU PE, QPST, 6.80 GB | 0 expected, **verify on arrival** | The EDL/QFIL-format package matching this EEA unit. The right recovery package *because* it is ARB0. |
| `14.1.0.224EX01` EX, QFIL, 6.76 GB | 0 expected | Alternative, wrong region. |
| `16.0.3.501EX01` / `16.0.5.701EX01` `Project_ID-23978`, QFIL, ~12.4 GB | **1** | Archive only. Never flash on this unit. |

Mirrors for the last three are third-party (`firmwarefile.com` →
`firmwaredrive.com`), with no published checksums, so the `mbn-verify` gate
above is what makes them trustworthy rather than their provenance.

A full EDL recovery kit may be assemblable from assets already held: the
mbn-verified boot-chain dumps, the ARB0 1301 full payload, the live GPT dumps
from `tools/gpt-linux.py`, and the `EDL Keys/` programmer. What is missing is a
`rawprogram`-style sector mapping (derivable from those GPT dumps) and the
attach test. That is ARB-matched by construction and strictly preferable to
trusting a stranger's archive.

## Claims here worth independent challenge

1. The fuse is 0 because an ARB0 chain boots daily.
2. Unlocking does not relax Qualcomm secure boot, so the ARB field cannot be
   edited or re-signed.
3. Custom ROMs do not raise ARB; their recommended firmware-update step does.
4. A read-only Sahara/firehose attach test writes nothing and fuses nothing.
