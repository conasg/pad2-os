/* RAM-only controlled native loading, gated behind explicit Shut down choice.
 * Source, config and memory checks run first. No shutdown notification/reset.
 * PAS verification remains in unmodified PILDxe. Physical reset after result. */
#include "Pad2FirmwareLoadPolicy.h"
#ifdef PAD2_FIRMWARE_POWER_OFF
#include "Pad2FirmwarePowerOff.h"
#endif
typedef struct {UINT64 *Pil,*Sdam,*Charger,*Pmic;UINT8 Config[2][568];} PAD2_FW_LOADER;
STATIC PAD2_FW_LOADER mPad2FwLoader;
STATIC UINT64 *Pad2FwRequire(EFI_GUID *Guid,UINT64 Revision,UINTN Slot,CHAR16 *Name) {
 UINT64 *P=NULL;EFI_STATUS S=gBS->LocateProtocol(Guid,NULL,(VOID **)&P);
 if(S!=EFI_SUCCESS||!P|| (Revision&&P[0]!=Revision)||!P[Slot])Pad2Stop(Name,EFI_UNSUPPORTED);
 return P;
}
#ifdef PAD2_VCS_DEFERRED_PROBE
#include "Pad2VcsDeferred.h"
#endif
#if defined(PAD2_OS_BYTE_PROBE) || defined(PAD2_OS_BYTE_LOAD)
#include "Pad2OsByte.h"
#include "Pad2FirmwareCombinedPolicy.h"
#endif
STATIC EFI_STATUS Pad2FwReadOs(VOID *Context,UINT8 *Value) {
 PAD2_FW_LOADER *L=Context;
 return ((EFI_STATUS(EFIAPI *)(UINT8,UINT32,UINT8,UINT32,UINT8 *))(UINTN)L->Sdam[1])(0,15,30,1,Value);
}
STATIC EFI_STATUS Pad2FwSetOs(VOID *Context,UINT32 Value) {
 PAD2_FW_LOADER *L=Context;return ((EFI_STATUS(EFIAPI *)(UINT32))(UINTN)L->Charger[56])(Value);
}
STATIC EFI_STATUS Pad2FwLoadOne(VOID *Context,UINTN Index) {
 PAD2_FW_LOADER *L=Context;
 mPad2FwReadBytes=0;mPad2FwFileOpens=0;mPad2FwLastFile=NULL;
 EFI_STATUS S=((EFI_STATUS(EFIAPI *)(VOID *))(UINTN)L->Pil[2])(L->Config[Index]);
 CHAR16 Text[192];UnicodeSPrint(Text,sizeof(Text),L"Native load: %r; RAM files %u, bytes %lu; last %a\r\n",
  S,(UINT32)mPad2FwFileOpens,mPad2FwReadBytes,mPad2FwLastFile?mPad2FwLastFile:"none");Pad2Message(Text);
 if(S==EFI_SUCCESS&&(!mPad2FwFileOpens||!mPad2FwReadBytes))return EFI_COMPROMISED_DATA;
 return S;
}
STATIC EFI_STATUS Pad2FwConnect(VOID *Context) {
 PAD2_FW_LOADER *L=Context;Pad2OpenShutdownChannel(L->Pmic);return EFI_SUCCESS;
}
STATIC VOID Pad2FwLoadProgress(VOID *Context,UINTN Step) {
 (VOID)Context;
 CHAR16 *Lines[]={L"",L"Checking PMIC OS mode before transition...\r\n",
  L"Setting native charging-firmware mode...\r\n",L"Verifying PMIC OS mode is now 0x00...\r\n",
  L"Loading and authenticating the ADSP device tree...\r\n",
  L"Loading and authenticating ADSP firmware...\r\n",L"Checking the charging connection...\r\n"};
 if(Step<ARRAY_SIZE(Lines))Pad2Message(Lines[Step]);
}
STATIC VOID Pad2FwControlledLoad(VOID) {
 EFI_GUID PilGuid={0x1f4f1da3,0x4d8d,0x4894,{0xba,0x2a,0x13,0xd3,0x20,0x7f,0x97,0x39}};
 EFI_GUID SdamGuid={0x66bf5742,0x3038,0x4049,{0x8e,0x9a,0x42,0x36,0xdb,0x77,0x06,0xdd}};
 EFI_GUID ChargerGuid={0xae6ae96e,0x483f,0x42ae,{0x9c,0xc1,0x9f,0xac,0x1b,0x58,0x47,0x28}};
 EFI_GUID PmicGuid={0x7429eb07,0xf2e3,0x4a6b,{0xaa,0x96,0xc9,0x09,0xcd,0x95,0x6e,0xf7}};
 EFI_GUID ProxyGuid={0x36fe27e1,0x33e9,0x45ad,{0x98,0xda,0xc8,0x84,0x38,0xca,0x88,0x16}};
 EFI_GUID NpaGuid={0x79d6c870,0x725e,0x489e,{0xa0,0xa1,0x27,0xe7,0xa5,0xd0,0xcb,0x35}};
 EFI_GUID ChipGuid={0xb0760469,0x970c,0x487a,{0xa4,0xb5,0x28,0xdb,0x7b,0x45,0xce,0xf1}};
 EFI_GUID DtbGuid={0x0389b776,0x625f,0x11eb,{0x83,0xbe,0xc7,0x41,0xa9,0x13,0xde,0x34}};
 EFI_GUID ScmGuid={0x77ed108d,0x8524,0x4b8b,{0x9d,0x2e,0x34,0x98,0x7a,0xec,0xb9,0xc1}};
 EFI_GUID BasicGuid={0xebd0a0a2,0xb9e5,0x4433,{0x87,0xc0,0x68,0xb6,0xb7,0x26,0x99,0xc7}};
 EFI_GUID GlinkGuid={0x3bfcf64d,0x00cd,0x41cb,{0xbe,0xa5,0xa7,0x6c,0x3a,0x24,0x3d,0xed}};
 VOID *Existing=NULL;
 if(gBS->LocateProtocol(&GlinkGuid,NULL,&Existing)!=EFI_NOT_FOUND)
  Pad2Stop(L"Existing charging transport before firmware load",EFI_ACCESS_DENIED);
 mPad2FwLoader.Pil=Pad2FwRequire(&PilGuid,0x10005,2,L"Native PIL loader interface");
 /* Reject any existing local PIL context rather than reload it. This does not
  * independently establish remote hardware state; also reject a published RX FIFO. */
 if(!mPad2FwLoader.Pil[5])Pad2Stop(L"Native PIL context lookup",EFI_UNSUPPORTED);
 for(UINT32 I=0;I<2;++I){UINT8 Scratch[568];
  EFI_STATUS Q=((EFI_STATUS(EFIAPI *)(UINT32,VOID *))(UINTN)mPad2FwLoader.Pil[5])(I?1:36,Scratch);
  if(Q!=EFI_NOT_FOUND)Pad2Stop(L"Existing or indeterminate PIL context",EFI_ACCESS_DENIED);
 }
 EFI_GUID SmemGuid={0xf4e5c7d0,0xd239,0x47cb,{0xaa,0xcd,0x7f,0x66,0xef,0x76,0x32,0x38}};
 UINT64 *Smem=Pad2FwRequire(&SmemGuid,0,4,L"Native shared-memory lookup");
 UINT64 Lookup[4]={((UINT64)480<<32)|2,0,0,0x40000000};
 EFI_STATUS Query=((EFI_STATUS(EFIAPI *)(VOID *))(UINTN)Smem[4])(Lookup);
 if(Query!=EFI_NOT_FOUND||Lookup[2])Pad2Stop(L"Existing or indeterminate remote receive buffer",EFI_ACCESS_DENIED);
 UINT64 Source=(UINT64)(UINTN)mPad2FwBytes;
 if(Source>MAX_UINT64-PAD2_FIRMWARE_SOURCE_BYTES ||
    (Source<0xa3180000ULL&&Source+PAD2_FIRMWARE_SOURCE_BYTES>0x9de80000ULL))
  Pad2Stop(L"Firmware source overlaps destination",EFI_COMPROMISED_DATA);
 mPad2FwLoader.Sdam=Pad2FwRequire(&SdamGuid,0x10002,1,L"Native SDAM read interface");
 mPad2FwLoader.Charger=Pad2FwRequire(&ChargerGuid,0x10026,56,L"Native OS-mode interface");
 mPad2FwLoader.Pmic=Pad2FwRequire(&PmicGuid,0x10009,8,L"Bounded PMIC channel interface");
 Pad2FwRequire(&ProxyGuid,0x10000,1,L"ADSP proxy interface");
 UINT64 *Dtb=Pad2FwRequire(&DtbGuid,0,6,L"Native configuration device tree");
 if(!Dtb[18]||!Dtb[19]||!Dtb[20]||!Dtb[21])Pad2Stop(L"Native device-tree methods",EFI_UNSUPPORTED);
 Pad2FwRequire(&ScmGuid,0,7,L"Native authentication service");
 UINT64 *Chip=Pad2FwRequire(&ChipGuid,0,15,L"Chip capability interface");UINT32 Disabled=1;
 EFI_STATUS S=((EFI_STATUS(EFIAPI *)(VOID *,UINT32,UINT32 *))(UINTN)Chip[15])(Chip,5,&Disabled);
 if(S!=EFI_SUCCESS||Disabled)Pad2Stop(L"ADSP capability unavailable",EFI_UNSUPPORTED);
 UINT64 *Npa=Pad2FwRequire(&NpaGuid,0x10003,19,L"Native resource query interface");
 #ifdef PAD2_VCS_DEFERRED_PROBE
 Pad2VcsDeferred(Npa);
 #endif
 CONST CHAR8 *Resources[]={"/vcs/vdd_lpi_mx","/vcs/vdd_lpi_cx","/icb/arbiter"};
 for(UINTN I=0;I<ARRAY_SIZE(Resources);++I){VOID *Handle=NULL;
  /* Public create-query-handle only looks up an existing resource; no vote. */
  S=((EFI_STATUS(EFIAPI *)(CONST CHAR8 *,VOID **))(UINTN)Npa[19])(Resources[I],&Handle);
  if(S!=EFI_SUCCESS||!Handle){CHAR16 Name[96];UnicodeSPrint(Name,sizeof(Name),L"ADSP resource %a unavailable",Resources[I]);Pad2Stop(Name,EFI_NOT_READY);}
 }
 if(!mPad2FwLoader.Pil[6])Pad2Stop(L"Native PIL configuration method",EFI_UNSUPPORTED);
 CONST CHAR16 *Names[]={L"FULL_ADSP_DTB",L"FULL_ADSP"};
 for(UINTN I=0;I<2;++I){UINT8 *C=mPad2FwLoader.Config[I],Zero[96]={0};
  S=((EFI_STATUS(EFIAPI *)(CONST CHAR16 *,VOID *))(UINTN)mPad2FwLoader.Pil[6])(Names[I],C);
  if(S!=EFI_SUCCESS)Pad2Stop(L"Copy native loading configuration",S);
  if(CompareMem(C+140,Zero,16)||CompareMem(C+156,&BasicGuid,16)||CompareMem(C+276,Zero,96)||
     CompareMem(C+260,I?(VOID *)&ProxyGuid:(VOID *)Zero,16)||C[258]!=(I?1:0))
   Pad2Stop(L"Unexpected loading source or proxy configuration",EFI_COMPROMISED_DATA);
  /* Isolate source; explicit DTB-first sequence replaces recursive PreImage. */
  SetMem(C+76,64,0);CopyMem(C+156,&mPad2FwGuid,16);SetMem(C+372,64,0);
 }
 Pad2Message(L"Loader dependencies verified. Starting a terminal RAM test.\r\n");
 #ifdef PAD2_OS_BYTE_PROBE
 Pad2OsByteProbe(mPad2FwLoader.Sdam,mPad2FwLoader.Charger);
 #endif
 PAD2_FW_LOAD_OPS Ops={&mPad2FwLoader,Pad2FwReadOs,Pad2FwSetOs,Pad2FwLoadOne,Pad2FwConnect,Pad2FwLoadProgress};
 UINTN Step=0;
 #ifdef PAD2_OS_BYTE_LOAD
 PAD2_OS_BYTE Byte={0};Byte.Sdam=mPad2FwLoader.Sdam;Byte.Charger=mPad2FwLoader.Charger;
 PAD2_OS_BYTE_OPS ByteOps={&Byte,Pad2OsResolve,Pad2OsNative,Pad2OsDirect,Pad2OsWriteZero};
 S=Pad2FwRunCombined(&ByteOps,&Ops,&Step);
 #else
 S=Pad2FwRunLoad(&Ops,&Step);
 #endif
 if(S!=EFI_SUCCESS){CHAR16 Text[96];UnicodeSPrint(Text,sizeof(Text),L"Firmware loading stopped at step %u.\r\n",(UINT32)Step);Pad2Message(Text);
  Pad2Stop(L"Controlled firmware startup; reset required",S);}
 #ifdef PAD2_FIRMWARE_POWER_OFF
 S=Pad2FwAcknowledgedPowerOff(mPad2FwLoader.Pmic);
 Pad2Stop(L"Shutdown acknowledgement or power-off; reset required",S);
 #endif
#ifdef PAD2_USB_FIRMWARE
 return; /* Explicit USB owner performs checked cleanup before OS handoff. */
#endif
 Pad2Message(L"FIRMWARE START AND CHARGING CONNECTION COMPLETE\r\nNo shutdown request sent. Physical reset required.\r\n");
 for(;;)CpuDeadLoop();
}
