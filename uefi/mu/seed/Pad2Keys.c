// SPDX-License-Identifier: GPL-2.0-only
/*
 * Read-only volume/power key polling through the SPMI PMIC arbiter v7
 * "observer" channel, before any driver exists.
 *
 * Derived from Project SunUEFI uefi/handoff/bootselect/EarlyKeys.c
 * (GPL-2.0-only; its own source notes: MiCode piano-w-oss / Linux
 * drivers/spmi/spmi-pmic-arb.c, observer channel = 0x8000 * EE + 0x20 * APID).
 *
 * caihong uses the same peripherals as SunUEFI's SM8750 tablet, but with the
 * volume keys the other way round (stock and mainline DTs: RESIN is
 * KEY_VOLUMEUP, the GPIO is KEY_VOLUMEDOWN; confirmed on the device):
 * PMK8550 PON at SID 0 / 0x1300 (PPID 0x013; RT_STS 0x1310: bit 7 KPDPWR,
 * bit 6 RESIN = volume up) and PM8550 GPIO 6 at SID 1 / 0x8D00 (PPID 0x18D;
 * RT_STS 0x8D10 bit 0, active low = volume down).
 *
 * Only issues one-byte EXT_READL commands to the observer channel. No PMIC
 * register write, IRQ setup, clock request or arbiter (re)initialisation.
 */
#include <Library/IoLib.h>
typedef UINT64 uint64_t;
typedef UINT32 uint32_t;
typedef UINT16 uint16_t;
typedef UINT8 uint8_t;
typedef struct { UINT16 PonApid, GpioApid; } CH_KEYS;
#define CH_KEY_POWER 1
#define CH_KEY_UP 2
#define CH_KEY_DOWN 4
static int PianoEarlyRead32(UINT64 Address, UINT32 *Value) {
  *Value = MmioRead32((UINTN)Address); return 1;
}
static int PianoEarlyWrite32(UINT64 Address, const UINT32 *Value) {
  MmioWrite32((UINTN)Address,*Value); return 1;
}

#define ARB_CORE 0x0C400000U
#define ARB_CFG  0x0C42D000U
#define ARB_OBS  0x0C440000U
#define PPID_PON  0x013
#define PPID_VOLDOWN_GPIO 0x18D




#ifndef CHBOOT_HOST
uint64_t ChCounter(void) {
  uint64_t Ticks;
  __asm__ volatile("isb\n mrs %0, cntvct_el0" : "=r"(Ticks));
  return Ticks;
}
uint64_t ChFrequency(void) {
  uint64_t Frequency;
  __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(Frequency));
  return Frequency;
}
#endif

static int FindApid(uint16_t Ppid, unsigned Count, uint16_t *Result) {
  int Found = 0;
  for (unsigned I = 0; I < Count; ++I) {
    uint32_t Map, Owner;
    if (!PianoEarlyRead32(ARB_CORE + 0x2000 + 4 * I, &Map)) return 0;
    if (!Map || ((Map >> 8) & 0xFFF) != Ppid) continue;
    if (!PianoEarlyRead32(ARB_CFG + 4 * I, &Owner)) return 0;
    if ((Owner & 7) == 0) { *Result = (uint16_t)I; Found = 1; }
  }
  return Found;
}

static int ReadByte(uint16_t Apid, uint16_t Address, uint8_t *Value) {
  uint64_t Channel = ARB_OBS + 0x20ULL * Apid;
  uint32_t Command = (1U << 27) | ((Address & 0xFFU) << 4), State, Data;
  uint64_t Frequency = ChFrequency(), Started = ChCounter();
  if (Apid >= 1024 || Frequency < 1000000 || Frequency > 2000000000ULL) return 0;
  /* This write only asks the observer to perform a one-byte EXT_READL. */
  if (!PianoEarlyWrite32(Channel, &Command)) return 0;
  for (unsigned Spin = 0; Spin < 100000; ++Spin) {
    if (!PianoEarlyRead32(Channel + 8, &State)) return 0;
    if (State & 1) {
      if ((State & 0xE) || !PianoEarlyRead32(Channel + 0x18, &Data)) return 0;
      *Value = (uint8_t)Data;
      return 1;
    }
    if (ChCounter() - Started >= Frequency / 1000) return 0;
  }
  return 0;
}

int ChKeysSample(const CH_KEYS *Keys, uint8_t *Pressed) {
  uint8_t Pon, Gpio;
  if (!ReadByte(Keys->PonApid, 0x1310, &Pon) || !ReadByte(Keys->GpioApid, 0x8D10, &Gpio)) return 0;
  *Pressed = ((Pon & 0x80) ? CH_KEY_POWER : 0) | ((Pon & 0x40) ? CH_KEY_UP : 0) |
             ((Gpio & 1) ? 0 : CH_KEY_DOWN);
  return 1;
}

/* Caller must already have checked CH_BOOTINFO.KeysOk (DTB describes this arbiter). */
int ChKeysStart(CH_KEYS *Keys) {
  uint32_t Version, Count;
  if (!Keys || !PianoEarlyRead32(ARB_CORE, &Version) || !PianoEarlyRead32(ARB_CORE + 4, &Count)) return 0;
  Count &= 0x7FF;
  if (Version < 0x70000000 || Version >= 0x80000000 || !Count || Count > 1024) return 0;
  return FindApid(PPID_PON, Count, &Keys->PonApid) && FindApid(PPID_VOLDOWN_GPIO, Count, &Keys->GpioApid);
}
