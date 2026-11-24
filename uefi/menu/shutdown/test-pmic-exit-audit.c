/* Executes the actual firmware audit adapter with modeled UEFI services.
 * Only the native SPMI instruction call is replaced with a read-only fixture.
 */
#include <Uefi.h>
#include <Protocol/LoadedImage.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BaseCryptLib.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <stdarg.h>
#include <openssl/sha.h>
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;static EFI_SYSTEM_TABLE System,*gST=&System;
static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL Console;
EFI_GUID gEfiLoadedImageProtocolGuid;
static _Alignas(4096) UINT8 Image[0x10000],Original[0x10000];
static EFI_LOADED_IMAGE_PROTOCOL Loaded;
static unsigned Mode,Reads,Stalls,Failures,Tpl,Watchdogs;
#ifdef PAD2_STATE_AUDIT_HOST_TEST
static unsigned AuxSubtype,AuxReads;
#endif
static jmp_buf End;
static UINT64 Printed[64][3];static unsigned PrintedCount;
VOID *EFIAPI CopyMem(VOID *D,CONST VOID *S,UINTN N){return memcpy(D,S,(size_t)N);}
VOID *EFIAPI SetMem(VOID *D,UINTN N,UINT8 V){return memset(D,V,(size_t)N);}
INTN EFIAPI CompareMem(CONST VOID *A,CONST VOID *B,UINTN N){return memcmp(A,B,(size_t)N);}
BOOLEAN EFIAPI Sha256HashAll(CONST VOID *P,UINTN N,UINT8 *Out){return SHA256(P,(size_t)N,Out)!=NULL;}
static VOID FreePool(VOID *P){free(P);}
static UINTN UnicodeSPrint(CHAR16 *B,UINTN N,CONST CHAR16 *F,...){
 (void)N;B[0]=0;
 if(F[0]=='%'&&F[1]=='0'&&F[2]=='2'&&F[3]=='l'){
  assert(PrintedCount<64);va_list A;va_start(A,F);
  for(unsigned I=0;I<3;++I)Printed[PrintedCount][I]=va_arg(A,UINT64);
  va_end(A);++PrintedCount;
 }
 return 0;
}
static VOID CpuDeadLoop(VOID){++Failures;longjmp(End,1);}
static UINT32 Pad2AuditTestRead(VOID *This,UINT32 Bus,UINT32 Slave,UINT32 Priority,UINT32 Address,UINT8 *Value,UINT32 Count,UINT32 *Bytes){
#ifdef PAD2_STATE_AUDIT_HOST_TEST
 if(Address==0x805||Address==0x852||Address==0x853){assert(This==Image+0x7098&&Bus==0&&Slave==0&&Priority==1&&Count==1);assert(Address==0x805||Address==0x852||Address==0x853);++Reads;++AuxReads;*Bytes=1;*Value=Address==0x805?(UINT8)AuxSubtype:Address==0x852?4:0x80;return 0;}
#endif
 assert(This==Image+0x7098&&Bus==0&&Slave==0&&Priority==1&&Count==1);++Reads;
 assert(Address==0x1315||Address==0x1318||(Address>=0x7445&&Address<=0x7447)||(Address>=0x744b&&Address<=0x74bf)||(Address>=0x754b&&Address<=0x75bf));
 if(Mode==7){*Bytes=0;return 0;}
 if(Mode==8)return 7;
 *Bytes=1;*Value=0;
 if(Address==0x1315)*Value=3;if(Address==0x1318)*Value=8;
 if(Address==0x7445)*Value=Mode==9?2:1;
 if(Address==0x7446)*Value=Mode==10?0:0x4b;
 if(Address==0x7447)*Value=Mode==11?2:0;
 if(Mode==12)Image[0x7875]=0; /* mutate native chain after first read */
 return 0;
}
#define PAD2_AUDIT_HOST_TEST 1
#include "Pad2PmicExitAudit.c"
#include "test-pon-read-reference.h"
#ifdef PAD2_STATE_AUDIT_HOST_TEST
#define PAD2_STATE_AUDIT_ENGINE_PRESENT 1
#include "Pad2ShutdownStateAudit.h"
#endif
static EFI_STATUS EFIAPI output(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *T,CHAR16 *S){(void)T;(void)S;return 0;}
static EFI_STATUS EFIAPI clear(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *T){(void)T;return 0;}
static EFI_STATUS EFIAPI position(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *T,UINTN A,UINTN B){(void)T;(void)A;(void)B;return 0;}
static EFI_STATUS EFIAPI cursor(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *T,BOOLEAN V){(void)T;(void)V;return 0;}
static EFI_TPL EFIAPI raise(EFI_TPL V){unsigned Old=Tpl;Tpl=(unsigned)V;return Old;}
static VOID EFIAPI restore(EFI_TPL V){Tpl=(unsigned)V;}
static EFI_STATUS EFIAPI alloc(EFI_MEMORY_TYPE T,UINTN N,VOID **P){(void)T;*P=malloc((size_t)N);return *P?0:EFI_OUT_OF_RESOURCES;}
static EFI_STATUS EFIAPI map(UINTN *N,EFI_MEMORY_DESCRIPTOR *M,UINTN *K,UINTN *Stride,UINT32 *V){
 (void)K;(void)V;*Stride=sizeof(*M);UINTN Size=(Mode==14?4:2)*sizeof(*M);
 if(!M||*N<Size){*N=Size;return EFI_BUFFER_TOO_SMALL;}*N=Size;memset(M,0,(size_t)Size);
 M[0].PhysicalStart=(UINTN)Image;M[0].NumberOfPages=sizeof(Image)/4096;M[0].Type=Mode==3?EfiMemoryMappedIO:EfiBootServicesCode;
 M[1].PhysicalStart=((UINTN)&Loaded)&~4095ULL;M[1].NumberOfPages=2;M[1].Type=EfiBootServicesData;
 if(Mode==14){
  M[0].PhysicalStart=(UINTN)Image;M[0].NumberOfPages=1;
  M[2].PhysicalStart=(UINTN)Image+0x1000;M[2].NumberOfPages=6;M[2].Type=EfiBootServicesCode;
  M[3].PhysicalStart=(UINTN)Image+0x7000;M[3].NumberOfPages=9;M[3].Type=EfiBootServicesData;
 }
 return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI locate(EFI_GUID *G,VOID *R,VOID **P){(void)G;(void)R;*P=Image+0x7098;return Mode==1?EFI_NOT_FOUND:0;}
static EFI_STATUS EFIAPI handles(EFI_LOCATE_SEARCH_TYPE S,EFI_GUID *G,VOID *K,UINTN *N,EFI_HANDLE **H){
 (void)S;(void)G;(void)K;*N=1;*H=malloc(sizeof(**H));(*H)[0]=(VOID *)1;return 0;
}
static EFI_STATUS EFIAPI handle(EFI_HANDLE H,EFI_GUID *G,VOID **P){(void)H;(void)G;*P=&Loaded;return 0;}
static EFI_STATUS EFIAPI stall(UINTN N){assert(N==20000000);if(++Stalls==2)longjmp(End,2);return 0;}
static EFI_STATUS EFIAPI watchdog(UINTN Timeout,UINT64 Code,UINTN Size,CHAR16 *Data){assert(!Timeout&&!Code&&!Size&&!Data);++Watchdogs;return 0;}
static void q(size_t At,UINT64 V){memcpy(Image+At,&V,8);}
static void setup(void){
#ifdef PAD2_STATE_AUDIT_HOST_TEST
 memset(mPad2StatePhases,0,sizeof(mPad2StatePhases));mPad2StateCount=mPad2StateAttempts=0;AuxSubtype=8;AuxReads=0;
#endif
 memcpy(Image,Original,sizeof(Image));memset(&mAudit,0,sizeof(mAudit));memset(mIrqs,0,sizeof(mIrqs));memset(mPon,0,sizeof(mPon));
 Loaded.ImageBase=Image;Loaded.ImageSize=sizeof(Image);Reads=Stalls=Failures=Watchdogs=0;Tpl=Mode==2?TPL_NOTIFY:TPL_APPLICATION;
 for(unsigned I=0;I<sizeof(mAuditTextRelocations)/sizeof(*mAuditTextRelocations);++I){
  UINT64 V;size_t At=mAuditTextRelocations[I];memcpy(&V,Original+At,8);q(At,V+(UINTN)Image);
 }
 q(0x7098,0x10003);q(0x70a0,(UINTN)Image+0x13ec);q(0x70a8,(UINTN)Image+0x14ac);
 q(0x7658,(UINTN)Image+0x71f0);q(0x71f0+24,(UINTN)Image+0x7160);Image[0x72e8]=1;
 for(unsigned Bus=0;Bus<2;++Bus){size_t At=Bus?0x71a8:0x7160,Heads=Bus?0x8d70:0x7670,Records=Bus?0x8f70:0x7870;
  q(At+24,(UINTN)Image+Heads);q(At+32,(UINTN)Image+Records);q(At+40,(UINTN)Image+0x7110);q(At+48,(UINTN)Image+(Bus?0x7148:0x7124));
  for(unsigned I=0;I<256;++I){Image[Heads+I*2]=0;Image[Heads+I*2+1]=4;}memset(Image+Records,0,(Bus?128:896)*6);
 }
 Image[0x7670+0x13*2+1]=0;Image[0x7871]=0x20;Image[0x7875]=4;
 Image[0x7670+0x74*2]=1;Image[0x7670+0x74*2+1]=0;Image[0x7870+6+5]=4;
 Image[0x7670+0x75*2]=2;Image[0x7670+0x75*2+1]=0;Image[0x7870+12+5]=4;
 if(Mode==4)Image[0x1000]^=1;
 if(Mode==5)Image[0x7160+23]=1;
 if(Mode==6)q(0x7160+24,1);
 if(Mode==13)Image[mAuditTextRelocations[0]]^=1;
 if(Mode==15){Image[0x7870+6+1]=1;Image[0x7870+12+1]=1;}
 if(Mode==16){const UINT8 Unpatched[]={0x40,0x05,0x00,0xb4,0xfd,0x7b,0xba,0xa9};memcpy(Image+0x154c,Unpatched,8);}
}
int main(int argc,char **argv){assert(argc==2);FILE *F=fopen(argv[1],"rb");assert(F);assert(fread(Original,1,sizeof(Original),F)==45056);fclose(F);
 Boot.RaiseTPL=raise;Boot.RestoreTPL=restore;Boot.AllocatePool=alloc;Boot.GetMemoryMap=map;Boot.LocateProtocol=locate;
 Boot.LocateHandleBuffer=handles;Boot.HandleProtocol=handle;Boot.Stall=stall;Boot.SetWatchdogTimer=watchdog;
 Console.OutputString=output;Console.ClearScreen=clear;Console.SetCursorPosition=position;Console.EnableCursor=cursor;System.ConOut=&Console;
#ifdef PAD2_STATE_AUDIT_HOST_TEST
 unsigned Cases=0;Mode=0;setup();
 assert(Pad2StateCapture(1)==EFI_ACCESS_DENIED&&!Reads);++Cases;
 for(unsigned Phase=0;Phase<4;++Phase){assert(Pad2StateCapture(Phase)==EFI_SUCCESS);assert(mPad2StatePhases[Phase].Complete);assert(mPad2StateCount==Phase+1&&!Pad2StateCaptureFailed());++Cases;}
 unsigned Saved=Reads;assert(Pad2StateCapture(3)==EFI_ACCESS_DENIED&&Reads==Saved);++Cases;
 assert(Pad2StateCapture(4)==EFI_ACCESS_DENIED&&Reads==Saved);++Cases;
 assert(Pad2StateSameIrq(&mPad2StatePhases[0].Irqs[0],&mPad2StatePhases[1].Irqs[0]));++Cases;
 assert(Pad2StateSamePon(&mPad2StatePhases[0],&mPad2StatePhases[1]));mPad2StatePhases[1].Pon[0][0]^=1;
 assert(!Pad2StateSamePon(&mPad2StatePhases[0],&mPad2StatePhases[1])&&mPad2StatePhases[0].Pon[0][0]==0);++Cases;
 mPad2StatePhases[1].Pon[0][0]^=1;mPad2StatePhases[1].PonStatus=EFI_DEVICE_ERROR;
 assert(!Pad2StateSamePon(&mPad2StatePhases[0],&mPad2StatePhases[1]));++Cases;
 for(unsigned Fault=0;Fault<5;++Fault){Mode=0;setup();assert(Pad2StateCapture(0)==EFI_SUCCESS);Mode=(unsigned[]){7,8,9,12,4}[Fault];unsigned Before=Reads;if(Fault==4)Image[0x1000]^=1;
  EFI_STATUS S=Pad2StateCapture(1);
  if(Fault<2){assert(S==EFI_SUCCESS&&mPad2StateCount==2&&mPad2StatePhases[1].Irqs[0].EnableStatus==EFI_DEVICE_ERROR);assert(!mPad2StatePhases[1].Irqs[0].EnableBytes);}
  else{assert(EFI_ERROR(S)&&mPad2StateCount==1&&!mPad2StatePhases[1].Complete&&Pad2StateCaptureFailed());unsigned After=Reads;assert(Pad2StateCapture(1)==EFI_ACCESS_DENIED&&Reads==After);}
  if(Fault==1)assert(mPad2StatePhases[1].Irqs[0].EnableNative==7);
  if(Fault==3)assert(Reads==Before+1);
  if(Fault==4)assert(Reads==Before);
  ++Cases;
 }
 Mode=0;setup();assert(Pad2StateCapture(0)==EFI_SUCCESS);Image[0x7670+0x13*2+1]=4;
 assert(Pad2StateCapture(1)==EFI_SUCCESS&&mPad2StatePhases[1].TablesChanged&&mPad2StatePhases[1].Irqs[0].Permission!=Pad2MapOk);++Cases;
 for(unsigned Subtype=1;Subtype<=9;++Subtype){if(Subtype!=1&&Subtype!=8&&Subtype!=9)continue;Mode=0;setup();AuxSubtype=Subtype;
  Image[0x7670+8*2]=3;Image[0x7670+8*2+1]=0;Image[0x7870+18]=0;Image[0x7870+18+5]=4;
  assert(Pad2StateCapture(0)==EFI_SUCCESS);PAD2_STATE_PHASE *P=&mPad2StatePhases[0];
  assert(P->AuxStatus[1]==EFI_SUCCESS&&P->Aux[1]==Subtype&&AuxReads==(Subtype==1?1:3));
  if(Subtype==1)assert(P->AuxStatus[2]==EFI_UNSUPPORTED&&P->AuxStatus[3]==EFI_UNSUPPORTED);
  else assert(P->AuxStatus[2]==EFI_SUCCESS&&P->AuxStatus[3]==EFI_SUCCESS&&P->Aux[2]==4&&P->Aux[3]==0x80);
  ++Cases;
 }
 Mode=0;setup();assert(Pad2StateCapture(0)==EFI_SUCCESS);Saved=Reads;
 Pad2StateSummary();Pad2StateAuxPage(0);Pad2StateIrqPage(0,0);Pad2StatePonPage(0,0);
 assert(Reads==Saved);++Cases;
 unsigned FullRingCases=0;
 for(unsigned Banks=1;Banks<=2;++Banks){struct nvmem_device Devices[2]={{0},{1}};struct nvmem_device *Pointers[]={&Devices[0],&Devices[1]};struct pmic_pon_log_dev Ref={Banks,Pointers};
  unsigned Total=117*Banks,Entries=Total/4;PAD2_STATE_PHASE *P=&mPad2StatePhases[0];
  for(unsigned I=0;I<234;++I)P->Pon[I/117][I%117]=mPon[I/117][I%117]=(UINT8)(I+1);
  for(unsigned EndAt=0;EndAt<Total;++EndAt){P->PonMeta[0]=(UINT8)(Banks-1);P->PonMeta[1]=(UINT8)(0x4b+EndAt%117);P->PonMeta[2]=(UINT8)(EndAt/117);P->PonStatus=EFI_SUCCESS;
   PrintedCount=0;for(unsigned At=0;At<Entries;At+=18)Pad2StatePonPage(0,At);assert(PrintedCount==Entries);
   int First=(int)EndAt-(int)Entries*4;if(First<0)First+=(int)Total;
   for(unsigned I=0;I<Entries;++I){struct pmic_pon_log_entry Entry;assert(pad2_reference_pon_read_entry(&Ref,(u32)(First+I*4),&Entry)>=0);
    assert(Printed[I][0]==Entry.state&&Printed[I][1]==Entry.event&&Printed[I][2]==((UINT64)Entry.data1<<8|Entry.data0));}
   ++FullRingCases;
  }
 }
 printf("PASS: %u actual multi-stage observer acquisition/partial-error/guard/subtype/no-retry/display cases and %u full-ring kernel comparisons\n",Cases,FullRingCases);
 return 0;
#else
 for(Mode=0;Mode<17;++Mode){setup();if(!setjmp(End))Pad2BootMenu();
  assert(Watchdogs==1);
  if((Mode>=1&&Mode<=6)||Mode==13||Mode==16)assert(Failures==1&&!Reads&&!Stalls);
  else{assert(!Failures&&Stalls==2&&Reads);if(Mode>=7&&Mode!=14&&Mode!=15)assert(mPonStatus!=EFI_SUCCESS);else assert(mPonStatus==EFI_SUCCESS&&Reads==242);}
  assert(Tpl==(Mode==2?TPL_NOTIFY:TPL_APPLICATION));
  if(Mode==12)assert(Reads==1&&mAudit.Diag.Failure==Pad2SnapChanged);
  if(Mode==16)assert(mAudit.EnvironmentStep==10);
  if(Mode==4||Mode==13)assert(mAudit.EnvironmentStep==12);
 }
 unsigned RingCases=0;
 for(unsigned Banks=1;Banks<=2;++Banks){
  struct nvmem_device Devices[2]={{0},{1}};struct nvmem_device *Pointers[]={&Devices[0],&Devices[1]};
  struct pmic_pon_log_dev Ref={Banks,Pointers};
  for(unsigned I=0;I<234;++I)mPon[I/117][I%117]=(UINT8)(I+1);
  unsigned Total=117*Banks,Entries=Total/4;
  for(unsigned EndAt=0;EndAt<Total;++EndAt){
   mPonMeta[0]=(UINT8)(Banks-1);mPonMeta[1]=(UINT8)(0x4b+EndAt%117);mPonMeta[2]=(UINT8)(EndAt/117);
   mPonStatus=EFI_SUCCESS;PrintedCount=0;AuditPonPage();assert(PrintedCount==12);
   int First=(int)EndAt-(int)Entries*4;if(First<0)First+=(int)Total;
   for(unsigned I=0;I<12;++I){struct pmic_pon_log_entry Entry;
    assert(pad2_reference_pon_read_entry(&Ref,(u32)(First+(Entries-12+I)*4),&Entry)>=0);
    assert(Printed[I][0]==Entry.state&&Printed[I][1]==Entry.event&&Printed[I][2]==((UINT64)Entry.data1<<8|Entry.data0));
   }
   ++RingCases;
  }
 }
 printf("PASS: 17 actual UEFI adapter cases including selected-patched positive and unpatched negative, plus %u kernel PON wrap comparisons\n",RingCases);
#endif
}
