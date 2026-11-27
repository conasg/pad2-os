/* Terminal, read-only preflight. No PIL load, PAS call, PMIC write or reset.
 * Missing live-state evidence must not be replaced with assumed firmware state. */
#include "Pad2Sha256.h"
#include "Pad2FirmwareSourceData.h"
#ifdef PAD2_FIRMWARE_SOURCE_PROBE
#include "Pad2FirmwareSourceProbe.h"
#endif
STATIC VOID Pad2FirmwarePreflight(VOID) {
 UINT8 Digest[32],Os=0xff;CHAR16 Text[160];EFI_STATUS Status;
 EFI_GUID SdamGuid={0x66bf5742,0x3038,0x4049,{0x8e,0x9a,0x42,0x36,0xdb,0x77,0x06,0xdd}};
 UINT64 *Sdam=NULL;
 if(!mPad2Base || !mPad2Header || mPad2Header->Magic[7]!='3' ||
    PAD2_FIRMWARE_SOURCE_OFFSET>mPad2PayloadCapacity ||
    PAD2_FIRMWARE_SOURCE_BYTES>mPad2PayloadCapacity-PAD2_FIRMWARE_SOURCE_OFFSET ||
    PAD2_FIRMWARE_SOURCE_OFFSET+PAD2_FIRMWARE_SOURCE_BYTES>mPad2Header->AndroidOffset)
   Pad2Stop(L"Firmware RAM source bounds",EFI_COMPROMISED_DATA);
 Pad2Message(L"Checking the original device firmware in RAM...\r\n");
 for(UINTN I=0;I<ARRAY_SIZE(mPad2FirmwareFiles);++I) {
   CONST PAD2_FW_FILE *F=&mPad2FirmwareFiles[I];
   if(F->Offset>PAD2_FIRMWARE_SOURCE_BYTES || !F->Bytes ||
      F->Bytes>PAD2_FIRMWARE_SOURCE_BYTES-F->Offset ||
      !Pad2Sha256Hash(mPad2Base+PAD2_FIRMWARE_SOURCE_OFFSET+F->Offset,F->Bytes,Digest) ||
      CompareMem(Digest,F->Digest,32))Pad2Stop(L"Firmware RAM file verification",EFI_COMPROMISED_DATA);
 }
 Pad2Message(L"All 60 original firmware files verified in RAM.\r\n");
 Status=gBS->LocateProtocol(&SdamGuid,NULL,(VOID **)&Sdam);
 if(EFI_ERROR(Status)||!Sdam||Sdam[0]!=0x10002||!Sdam[1])
   Pad2Stop(L"Read-only PMIC state interface",EFI_UNSUPPORTED);
 /* Same tuple as native EFI_PmicSchgSetOS's read, never its write. */
 Status=((EFI_STATUS(EFIAPI *)(UINT8,UINT32,UINT8,UINT32,UINT8 *))(UINTN)Sdam[1])(0,15,30,1,&Os);
 if(EFI_ERROR(Status))Pad2Stop(L"Read PMIC OS state",Status);
 UnicodeSPrint(Text,sizeof(Text),L"PMIC OS-state byte: 0x%02x\r\n",(UINT32)Os);Pad2Message(Text);
 if(Os!=(Os&0x0e))
   Pad2Message(L"Native charger setup would change this byte. No write performed.\r\n");
 else Pad2Message(L"Native charger setup would leave this byte unchanged.\r\n");
 #ifdef PAD2_FIRMWARE_SOURCE_PROBE
 Pad2FwSourceProbe();
 #endif
#ifdef PAD2_USB_FIRMWARE
 return; /* Explicit USB owner performs checked cleanup before OS handoff. */
#endif
 Pad2Message(L"READ-ONLY FIRMWARE PREFLIGHT COMPLETE\r\nNo firmware started. No PMIC state changed.\r\nPhysical reset required.\r\n");
 for(;;)CpuDeadLoop();
}
