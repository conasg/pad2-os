/* Terminal RAM diagnostic. Reads native tables, PMIC IRQ status and PON SDAM.
 * No register writes, storage, OS handoff, reset or firmware startup calls.
 */
#include <Protocol/LoadedImage.h>
#include <Library/BaseCryptLib.h>
#include <Library/BaseMemoryLib.h>
#define PAD2_EDK2 1
#pragma GCC diagnostic ignored "-Wunused-function"
#include "Pad2SpmiSnapshot.h"
#include "Pad2OsMemory.h"
typedef struct {
 EFI_HANDLE ImageHandle;UINT8 *Base;UINTN Size;UINT64 *Protocol;
 PAD2_IRQ_SNAPSHOT Tables,Scratch,Current;PAD2_SPMI_DIAG Diag;
 UINT8 TextScratch[0x6000];
 UINT32 LastNative,LastBytes;
 UINTN EnvironmentStep,RelocationOffset;UINT64 RelocationValue;UINT8 ObservedDigest[32];
} PAD2_AUDIT_CONTEXT;
static PAD2_AUDIT_CONTEXT mAudit;
static EFI_GUID mAuditSpmiGuid={0xfa5f306b,0xf47d,0x4ac4,{0xa4,0x7d,0x88,0x2f,0x82,0x04,0xec,0x30}};
/* Selected SPMIDxe.inf names SPMIDxe.patched.efi, including the exact existing
 * eight-byte return-success stub at 154c. Do not accept the original driver. */
static CONST UINT8 mAuditTextHash[32]={0x9d,0x74,0xce,0xa4,0xf4,0xdb,0x1e,0x06,0x87,0x57,0x13,0xca,0x2d,0xed,0x73,0xbd,0x3b,0xcc,0x23,0x31,0x4e,0x57,0x96,0x01,0x08,0x23,0xf0,0x58,0xcc,0x4c,0x97,0x3e};
static CONST UINTN mAuditTextRelocations[]={0x10c0,0x10c8,0x25f8,0x2600,0x2608,0x2650,0x2668};
static CHAR16 *mAuditEnvironmentNames[]={L"none",L"TPL",L"loaded image protocol",L"loaded image memory",L"image lifetime",L"SPMI service",L"image alignment",L"text memory",L"protocol memory",L"protocol slots",L"selected compatibility stub",L"text relocation",L"text digest"};
static VOID AuditText(CHAR16 *Text){if(gST->ConOut)gST->ConOut->OutputString(gST->ConOut,Text);}
static VOID AuditLine(CHAR16 *Format,UINT64 A,UINT64 B,UINT64 C,UINT64 D){
 CHAR16 Text[256];UnicodeSPrint(Text,sizeof(Text),Format,A,B,C,D);AuditText(Text);
}
static VOID AuditClear(VOID){if(gST->ConOut){gST->ConOut->ClearScreen(gST->ConOut);gST->ConOut->SetCursorPosition(gST->ConOut,0,0);gST->ConOut->EnableCursor(gST->ConOut,FALSE);}}
static VOID AuditStop(CHAR16 *Where,EFI_STATUS Status){
 CHAR16 Text[256];UnicodeSPrint(Text,sizeof(Text),L"\r\nREAD-ONLY AUDIT STOP: %s: %r\r\n",Where,Status);AuditText(Text);
 AuditLine(L"Snapshot reason %lu; bus %lu; offset 0x%lx; reads %lu\r\n",mAudit.Diag.Failure,mAudit.Diag.Bus,mAudit.Diag.Offset,mAudit.Diag.Reads);
 if(mAudit.EnvironmentStep<sizeof(mAuditEnvironmentNames)/sizeof(*mAuditEnvironmentNames)){
  UnicodeSPrint(Text,sizeof(Text),L"Environment check %lu: %s\r\n",mAudit.EnvironmentStep,mAuditEnvironmentNames[mAudit.EnvironmentStep]);AuditText(Text);
 }
 AuditLine(L"Image base 0x%lx; size 0x%lx\r\nRelocation 0x%lx; value 0x%lx\r\n",(UINTN)mAudit.Base,mAudit.Size,mAudit.RelocationOffset,mAudit.RelocationValue);
 if(mAudit.EnvironmentStep==12){
  for(UINTN Row=0;Row<2;++Row){AuditText(Row?L"SHA256 B: ":L"SHA256 A: ");
   for(UINTN I=Row*16;I<(Row+1)*16;++I){UnicodeSPrint(Text,sizeof(Text),L"%02x",(UINT32)mAudit.ObservedDigest[I]);AuditText(Text);}AuditText(L"\r\n");
  }
 }
#ifndef PAD2_AUDIT_STOP_FOOTER
#define PAD2_AUDIT_STOP_FOOTER L"No shutdown attempted. Physical reset required.\r\n"
#endif
 AuditText(PAD2_AUDIT_STOP_FOOTER);for(;;)CpuDeadLoop();
}
static UINT64 AuditEnvironment(VOID *Context){
 PAD2_AUDIT_CONTEXT *C=Context;C->EnvironmentStep=1;EFI_TPL Tpl=gBS->RaiseTPL(TPL_HIGH_LEVEL);gBS->RestoreTPL(Tpl);
 if(Tpl!=TPL_APPLICATION)return EFI_UNSUPPORTED;
 C->EnvironmentStep=2;EFI_LOADED_IMAGE_PROTOCOL *L=NULL;
 EFI_STATUS S=gBS->HandleProtocol(C->ImageHandle,&gEfiLoadedImageProtocolGuid,(VOID **)&L);
 if(S!=EFI_SUCCESS||!L)return EFI_NOT_READY;
 C->EnvironmentStep=3;S=Pad2OsRange(L,sizeof(*L),8,FALSE);if(S!=EFI_SUCCESS)return S;
 C->EnvironmentStep=4;
 if(L->ImageBase!=C->Base||L->ImageSize!=C->Size)return EFI_COMPROMISED_DATA;
 C->EnvironmentStep=5;VOID *Protocol=NULL;S=gBS->LocateProtocol(&mAuditSpmiGuid,NULL,&Protocol);
 if(S!=EFI_SUCCESS||Protocol!=C->Protocol)return EFI_NOT_READY;
 /* Validate each region actually read. Native RX text and writable image data
  * may occupy separate memory-map descriptors; do not require one descriptor
  * to span the whole loaded image. Every later table copy checks its range. */
 C->EnvironmentStep=6;if(((UINTN)C->Base&4095)!=0)return EFI_COMPROMISED_DATA;
 C->EnvironmentStep=7;S=Pad2OsRange(C->Base+0x1000,0x6000,4096,TRUE);if(S!=EFI_SUCCESS)return S;
 C->EnvironmentStep=8;S=Pad2OsRange(C->Base+0x7098,24,8,TRUE);if(S!=EFI_SUCCESS)return S;
 C->EnvironmentStep=9;
 if((UINT8 *)C->Protocol!=C->Base+0x7098||C->Protocol[0]!=0x10003||
    C->Protocol[1]!=(UINTN)C->Base+0x13ec||C->Protocol[2]!=(UINTN)C->Base+0x14ac)
  return EFI_COMPROMISED_DATA;
 C->EnvironmentStep=10;
 CONST UINT8 Stub[]={0xe0,0x03,0x1f,0x2a,0xc0,0x03,0x5f,0xd6};
 if(CompareMem(C->Base+0x154c,Stub,sizeof(Stub)))return EFI_COMPROMISED_DATA;
 /* PE ImageBase is zero in this pinned binary. Normalize only its seven
  * DIR64 text relocations; every other code byte remains in the hash. */
 CopyMem(C->TextScratch,C->Base+0x1000,sizeof(C->TextScratch));
 C->EnvironmentStep=11;
 for(UINTN I=0;I<sizeof(mAuditTextRelocations)/sizeof(*mAuditTextRelocations);++I){
  UINTN At=mAuditTextRelocations[I]-0x1000;
  UINT64 Value=Pad2SnapQ(C->TextScratch+At);
  C->RelocationOffset=mAuditTextRelocations[I];C->RelocationValue=Value;
  if(Value<(UINTN)C->Base)return EFI_COMPROMISED_DATA;
  Value-=(UINTN)C->Base;CopyMem(C->TextScratch+At,&Value,8);
 }
 C->EnvironmentStep=12;
 if(!Sha256HashAll(C->TextScratch,sizeof(C->TextScratch),C->ObservedDigest)||CompareMem(C->ObservedDigest,mAuditTextHash,32))return EFI_COMPROMISED_DATA;
 C->EnvironmentStep=0;
 return EFI_SUCCESS;
}
static UINT64 AuditCopy(VOID *Context,UINT64 Address,size_t Size,VOID *Out,size_t *Copied){
 PAD2_AUDIT_CONTEXT *C=Context;*Copied=0;
 if(Address<(UINTN)C->Base||Address-(UINTN)C->Base>C->Size||Size>C->Size-(Address-(UINTN)C->Base))return EFI_COMPROMISED_DATA;
 EFI_STATUS S=Pad2OsRange((VOID *)(UINTN)Address,Size,1,TRUE);if(S!=EFI_SUCCESS)return S;
 CopyMem(Out,(VOID *)(UINTN)Address,Size);*Copied=Size;return EFI_SUCCESS;
}
static int AuditPermission(UINT8 Bus,UINT8 Slave,UINT8 Peripheral,int RequireIrq){
 if(Bus>1)return Pad2MapInvalid;
 PAD2_IRQ_BUS_SNAPSHOT *B=&mAudit.Tables.Buses[Bus];PAD2_SPMI_OWNERSHIP Result;
 PAD2_SPMI_MAP Map={B->Heads,256,B->Records,(size_t)B->ChannelCount*6,B->Owners,10,B->ChannelCount,B->CurrentOwner};
 return Pad2SpmiResolve(&Map,Slave,Peripheral,&Result,RequireIrq);
}
static EFI_STATUS AuditRead(UINT8 Bus,UINT8 Slave,UINT16 Address,UINT8 *Value){
 mAudit.LastNative=MAX_UINT32;mAudit.LastBytes=0;
 PAD2_SPMI_SOURCE Source={&mAudit,(UINTN)mAudit.Base,mAudit.Size,AuditEnvironment,AuditCopy};
 EFI_STATUS S=Pad2SpmiSnapshot(&Source,&mAudit.Current,&mAudit.Scratch,&mAudit.Diag);
 if(S!=EFI_SUCCESS)return S;
 if(!Pad2BindingSame(&mAudit.Tables,&mAudit.Current)){
  mAudit.Diag.Failure=Pad2SnapChanged;return EFI_COMPROMISED_DATA;
 }
 if(AuditPermission(Bus,Slave,(UINT8)(Address>>8),0)!=Pad2MapOk)return EFI_ACCESS_DENIED;
 S=AuditEnvironment(&mAudit);if(S!=EFI_SUCCESS)return S;
 UINT32 Bytes=0;*Value=0xff;
 UINT32 Native=
#ifdef PAD2_AUDIT_HOST_TEST
  Pad2AuditTestRead
#else
  ((UINT32(EFIAPI *)(VOID *,UINT32,UINT32,UINT32,UINT32,UINT8 *,UINT32,UINT32 *))(UINTN)mAudit.Protocol[1])
#endif
  (mAudit.Protocol,Bus,Slave,1,Address,Value,1,&Bytes);
 mAudit.LastNative=Native;mAudit.LastBytes=Bytes;
 if(Native||Bytes!=1)return EFI_DEVICE_ERROR;
 return EFI_SUCCESS;
}
typedef struct {PAD2_IRQ_TARGET Target;UINT8 Enabled,Latched;EFI_STATUS Status;int Permission;} AUDIT_IRQ;
static AUDIT_IRQ mIrqs[72];
static UINT8 mPon[2][117],mPonMeta[3];static EFI_STATUS mPonStatus;
static EFI_STATUS AuditPonRead(VOID){
 for(UINTN I=0;I<3;++I){EFI_STATUS S=AuditRead(0,0,(UINT16)(0x7445+I),&mPonMeta[I]);if(S!=EFI_SUCCESS)return S;}
 UINTN Count=(UINTN)mPonMeta[0]+1;
 if(Count>2||mPonMeta[1]<0x4b||mPonMeta[1]>0xbf||mPonMeta[2]>=Count)return EFI_COMPROMISED_DATA;
 for(UINTN Bank=0;Bank<Count;++Bank)for(UINTN At=0;At<117;++At){
  EFI_STATUS S=AuditRead(0,0,(UINT16)(0x744b+Bank*0x100+At),&mPon[Bank][At]);if(S!=EFI_SUCCESS)return S;
 }
 UINT8 Meta[3];
 for(UINTN I=0;I<3;++I){EFI_STATUS S=AuditRead(0,0,(UINT16)(0x7445+I),&Meta[I]);if(S!=EFI_SUCCESS)return S;}
 return CompareMem(Meta,mPonMeta,3)?EFI_NOT_READY:EFI_SUCCESS;
}
static VOID AuditIrqPage(VOID){
 AuditClear();AuditText(L"PMIC EXIT AUDIT - READ ONLY\r\nNative image, relocated tables and ownership verified.\r\n");
 UINTN Owned=0,Active=0,Denied=0,Failed=0;
 for(UINTN I=0;I<72;++I){AUDIT_IRQ *R=&mIrqs[I];if(R->Permission!=Pad2MapOk){++Denied;continue;}++Owned;
  if(R->Status!=EFI_SUCCESS){++Failed;continue;}if(R->Enabled||R->Latched)++Active;
 }
 AuditLine(L"Targets 72; owned %lu; refused %lu; read errors %lu\r\nActive IRQ targets: %lu\r\n",Owned,Denied,Failed,Active);
 UINTN Shown=0;for(UINTN I=0;I<72&&Shown<8;++I){AUDIT_IRQ *R=&mIrqs[I];if(R->Permission||R->Status||(!R->Enabled&&!R->Latched))continue;
  AuditLine(L"Bus %lu slave %lu reg 0x%04lx: enable/latch 0x%04lx\r\n",R->Target.Bus,R->Target.Slave,R->Target.Peripheral,((UINTN)R->Enabled<<8)|R->Latched);++Shown;
 }
 AuditText(L"No interrupt cleared. No shutdown attempted.\r\nPower-event page follows in 20 seconds.\r\n");
}
static VOID AuditPonPage(VOID){
 AuditClear();AuditText(L"PMIC POWER-EVENT HISTORY - READ ONLY\r\n");
 if(mPonStatus!=EFI_SUCCESS){AuditLine(L"Power-event read refused/failed: 0x%lx\r\n",mPonStatus,0,0,0);}
 else{
  UINTN Total=((UINTN)mPonMeta[0]+1)*117,Entries=Total/4,End=(UINTN)mPonMeta[2]*117+mPonMeta[1]-0x4b;
  AuditLine(L"SDAM count %lu; next bank %lu offset 0x%lx\r\nRecent entries: state / event / data (hex)\r\n",(UINTN)mPonMeta[0]+1,mPonMeta[2],mPonMeta[1],0);
  for(UINTN I=Entries>12?Entries-12:0;I<Entries;++I){UINT8 E[4];UINTN Start=(End+Total-Entries*4+I*4)%Total;
   for(UINTN J=0;J<4;++J){UINTN At=(Start+J)%Total;E[J]=mPon[At/117][At%117];}
   if(!(E[0]|E[1]|E[2]|E[3]))continue;
   AuditLine(L"%02lx / %02lx / %04lx\r\n",E[0],E[1],((UINTN)E[2]<<8)|E[3],0);
  }
 }
 AuditText(L"07: reset type; 01: power-on trigger.\r\nNo writes, shutdown, firmware start or OS handoff.\r\nPages repeat. Physical reset when finished.\r\n");
}
static VOID Pad2BootMenu(VOID){
 AuditClear();AuditText(L"Starting read-only PMIC audit...\r\n");
 EFI_STATUS S=gBS->SetWatchdogTimer(0,0,0,NULL);if(S!=EFI_SUCCESS)AuditStop(L"EFI watchdog",S);
 VOID *Protocol=NULL;S=gBS->LocateProtocol(&mAuditSpmiGuid,NULL,&Protocol);if(S!=EFI_SUCCESS||!Protocol)AuditStop(L"SPMI protocol",S);
 mAudit.Protocol=Protocol;EFI_HANDLE *Handles=NULL;UINTN Count=0;
 S=gBS->LocateHandleBuffer(ByProtocol,&gEfiLoadedImageProtocolGuid,NULL,&Count,&Handles);if(S!=EFI_SUCCESS)AuditStop(L"Image enumeration",S);
 for(UINTN I=0;I<Count;++I){EFI_LOADED_IMAGE_PROTOCOL *L=NULL;
  if(gBS->HandleProtocol(Handles[I],&gEfiLoadedImageProtocolGuid,(VOID **)&L)!=EFI_SUCCESS||!L)continue;
  if(Pad2OsRange(L,sizeof(*L),8,FALSE)!=EFI_SUCCESS)continue;
  if((UINTN)L->ImageBase>MAX_UINT64-L->ImageSize||L->ImageSize<0xa000||L->ImageSize>0x100000)continue;
  if((UINTN)Protocol==(UINTN)L->ImageBase+0x7098){mAudit.ImageHandle=Handles[I];mAudit.Base=L->ImageBase;mAudit.Size=(UINTN)L->ImageSize;break;}
 }
 FreePool(Handles);if(!mAudit.Base)AuditStop(L"Native SPMI loaded-image identity",EFI_NOT_FOUND);
 PAD2_SPMI_SOURCE Source={&mAudit,(UINTN)mAudit.Base,mAudit.Size,AuditEnvironment,AuditCopy};
 S=Pad2SpmiSnapshot(&Source,&mAudit.Tables,&mAudit.Scratch,&mAudit.Diag);if(S!=EFI_SUCCESS)AuditStop(L"Native mapping snapshot",S);
 for(UINTN I=0;I<72;++I){AUDIT_IRQ *R=&mIrqs[I];R->Target=Pad2NativeIrqTargets[I];
  R->Permission=AuditPermission(R->Target.Bus,R->Target.Slave,(UINT8)(R->Target.Peripheral>>8),1);
  if(R->Permission)continue;
  R->Status=AuditRead(R->Target.Bus,R->Target.Slave,(UINT16)(R->Target.Peripheral+0x15),&R->Enabled);
  if(R->Status==EFI_SUCCESS)R->Status=AuditRead(R->Target.Bus,R->Target.Slave,(UINT16)(R->Target.Peripheral+0x18),&R->Latched);
 }
 mPonStatus=AuditPonRead();
 /* All data acquisition ends here. Display cycles only; no unchanged retries. */
 for(;;){AuditIrqPage();gBS->Stall(20000000);AuditPonPage();gBS->Stall(20000000);}
}
