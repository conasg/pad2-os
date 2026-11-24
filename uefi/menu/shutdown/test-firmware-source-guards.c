#define main RamFsTestMain
#include "test-firmware-ramfs.c"
#undef main
#include <setjmp.h>
static jmp_buf Stop;
static unsigned Scenario,Stopped,Messages;
static EFI_STATUS LastStatus;
static UINT8 *mPad2Base;
static VOID Pad2Stop(CHAR16 *Text,EFI_STATUS S){(void)Text;LastStatus=S;++Stopped;longjmp(Stop,1);}
static VOID Pad2Message(CHAR16 *Text){(void)Text;++Messages;}
static VOID CpuDeadLoop(VOID){longjmp(Stop,2);}
static UINTN UnicodeSPrint(CHAR16 *Out,UINTN N,CONST CHAR16 *Fmt,...){(void)Out;(void)N;(void)Fmt;return 0;}
static BOOLEAN Sha256HashAll(CONST VOID *B,UINTN N,UINT8 *D){(void)B;(void)N;(void)D;return FALSE;}
#include "Pad2FirmwareSourceProbe.h"
static EFI_STATUS EFIAPI alloc(EFI_MEMORY_TYPE T,UINTN N,VOID **P){(void)T;*P=malloc(N);return *P?EFI_SUCCESS:EFI_OUT_OF_RESOURCES;}
static EFI_STATUS EFIAPI release(VOID *P){free(P);return EFI_SUCCESS;}
static VOID *Outstanding;
static EFI_STATUS EFIAPI map(UINTN *N,EFI_MEMORY_DESCRIPTOR *M,UINTN *K,UINTN *Stride,UINT32 *Version){
 *Stride=sizeof(*M);*Version=1;*K=1;
 if(!M){*N=2*sizeof(*M);return EFI_BUFFER_TOO_SMALL;}
 Outstanding=M;assert(*N>=2*sizeof(*M));memset(M,0,2*sizeof(*M));*N=2*sizeof(*M);
 M[0].Type=M[1].Type=EfiReservedMemoryType;
 M[0].PhysicalStart=0x9de80000;M[0].NumberOfPages=0x80000/4096;
 M[1].PhysicalStart=0x9df00000;M[1].NumberOfPages=0x5280000/4096;
 if(Scenario==1)M[1].Type=EfiConventionalMemory;
 if(Scenario==2)M[1].PhysicalStart+=4096;
 if(Scenario==3)M[1].NumberOfPages=MAX_UINT64;
 if(Scenario==4)*Stride=1;
 return Scenario==5?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI config(CONST CHAR16 *Name,VOID *Out){
 UINT8 *C=Out;unsigned IsDtb=Name[9]=='_';UINT64 Start=IsDtb?0x9de80000:0x9df00000,Size=IsDtb?0x80000:0x5280000;
 UINT32 Type=2,Id=IsDtb?36:1;memset(C,0,568);memcpy(C+8,&Type,4);memcpy(C+236,&Id,4);
 memcpy(C+240,&Start,8);memcpy(C+248,&Size,8);name((CHAR16 *)(C+12),IsDtb?"full_adsp_dtb":"full_adsp");
 name((CHAR16 *)(C+172),IsDtb?"\\image\\adsp_dtb":"\\image\\adsp");
 if(!IsDtb)name((CHAR16 *)(C+372),"FULL_ADSP_DTB");
 if(Scenario==1)C[8]=1;if(Scenario==2)C[236]=99;if(Scenario==3)C[240]^=1;
 if(Scenario==4)C[248]^=1;if(Scenario==5)C[172]='X';if(Scenario==6)C[372]='X';
 if(Scenario==7)C[436]='X';if(Scenario==8)C[12]='X';
 return Scenario==9?5:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI locate(EFI_GUID *G,VOID *R,VOID **Out){
 (void)G;(void)R;static UINT64 Table[7];memset(Table,0,sizeof(Table));Table[0]=0x10005;Table[6]=(UINTN)config;*Out=Table;
 if(Scenario==10)Table[0]=0;if(Scenario==11)Table[6]=0;return Scenario==12?EFI_NOT_FOUND:EFI_SUCCESS;
}
#ifndef PAD2_GUARD_TEST_NAME
#define PAD2_GUARD_TEST_NAME main
#endif
int PAD2_GUARD_TEST_NAME(void){
 Boot.AllocatePool=alloc;Boot.FreePool=release;Boot.GetMemoryMap=map;Boot.LocateProtocol=locate;
 for(Scenario=0;Scenario<6;++Scenario){Stopped=0;Outstanding=NULL;
  if(!setjmp(Stop))Pad2FwCheckMemory();
  assert(Stopped==(Scenario!=0));if(Stopped&&Outstanding)free(Outstanding);
 }
 for(Scenario=0;Scenario<13;++Scenario){Stopped=0;
  if(!setjmp(Stop))Pad2FwCheckConfig();assert(Stopped==(Scenario!=0));
 }
 puts("PASS:19 configuration/memory guard cases, including native non-EFI error status");return 0;
}
