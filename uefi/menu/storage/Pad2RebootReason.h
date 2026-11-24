/* Fastboot from the menu: leave ABL's "bootloader" restart reason, then restart.
 *
 * This is the same note Linux leaves for `caihong-boot restart bootloader` (its
 * nvmem-reboot-mode, pmk8550.dtsi: mode-bootloader = <0x02>, cell SDAM1 0x48 bits 1..7,
 * so the byte becomes 0x04) and that linux/rootfs/shutdown/caihong-restart writes for a
 * Linux restart (0x28 -> 0x50). ABL reads it on the next boot and clears it.
 *
 * One SPMI write of one PMIC byte (PMK8550 SID 0, 0x7148), through this EE's own
 * arbiter channel, as drivers/spmi/spmi-pmic-arb.c does for v7: the channel is used
 * only if the ownership table gives the peripheral to EE 0 (FindApid), the byte is
 * written only if no other reason is pending, and it is read back before restarting.
 * Needs Pad2Keys.c (arbiter constants, FindApid, ReadByte) in the same unit.
 */
#ifndef PAD2_REBOOT_REASON_H
#define PAD2_REBOOT_REASON_H
#define PAD2_SDAM1_PPID 0x071
#define PAD2_REASON_ADDR 0x7148
#define PAD2_REASON_BOOTLOADER 0x04   /* 0x02 << 1 */
#define PAD2_ARB_CHNLS 0x0C500000U

STATIC CONST CHAR8 *mPad2ReasonStep;

STATIC int Pad2SpmiWriteByte(UINT16 Apid, UINT16 Address, UINT8 Value) {
  UINT64 Channel = PAD2_ARB_CHNLS + 0x1000ULL * Apid;
  UINT32 Data = Value, Command = (0U << 27) | ((Address & 0xFFU) << 4) | 0U; /* EXT_WRITEL, 1 byte */
  UINT64 Frequency = ChFrequency(), Started = ChCounter();
  UINT32 State;
  if (Apid >= 1024 || Frequency < 1000000 || Frequency > 2000000000ULL) return 0;
  if (!PianoEarlyWrite32(Channel + 0x10, &Data)) return 0;      /* WDATA0 */
  if (!PianoEarlyWrite32(Channel, &Command)) return 0;          /* CMD */
  for (;;) {
    if (!PianoEarlyRead32(Channel + 8, &State)) return 0;        /* STATUS */
    if (State & 1) return (State & 0xE) == 0;                    /* done; failed/denied/dropped */
    if (ChCounter() - Started >= Frequency / 100) return 0;      /* 10 ms */
  }
}

STATIC EFI_STATUS Pad2SetRebootReasonBootloader(VOID) {
  UINT32 Version, Count;
  UINT16 Apid = 0;
  UINT8 Before, After;
  mPad2ReasonStep = "arbiter";
  if (!PianoEarlyRead32(ARB_CORE, &Version) || !PianoEarlyRead32(ARB_CORE + 4, &Count)) return EFI_DEVICE_ERROR;
  Count &= 0x7FF;
  if (Version < 0x70000000 || Version >= 0x80000000 || !Count || Count > 1024) return EFI_UNSUPPORTED;
  mPad2ReasonStep = "restart-reason channel";
  if (!FindApid(PAD2_SDAM1_PPID, Count, &Apid)) return EFI_ACCESS_DENIED;
  mPad2ReasonStep = "read";
  if (!ReadByte(Apid, PAD2_REASON_ADDR, &Before)) return EFI_DEVICE_ERROR;
  if ((Before & 0xFE) == PAD2_REASON_BOOTLOADER) return EFI_SUCCESS;
  if (Before & 0xFE) { mPad2ReasonStep = "another restart reason is pending"; return EFI_ALREADY_STARTED; }
  mPad2ReasonStep = "write";
  if (!Pad2SpmiWriteByte(Apid, PAD2_REASON_ADDR, (UINT8)((Before & 1) | PAD2_REASON_BOOTLOADER))) return EFI_DEVICE_ERROR;
  mPad2ReasonStep = "read-back";
  if (!ReadByte(Apid, PAD2_REASON_ADDR, &After) || (After & 0xFE) != PAD2_REASON_BOOTLOADER) return EFI_DEVICE_ERROR;
  return EFI_SUCCESS;
}
#endif
