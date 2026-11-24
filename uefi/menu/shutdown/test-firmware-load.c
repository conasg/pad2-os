/* Full controlled-load adapter against modeled UEFI/PMIC/PIL boundaries.
 * Checks no PMIC write before prerequisites and no subsequent load after error. */
#define PAD2_GUARD_TEST_NAME SourceGuardMain
#include "test-firmware-source-guards.c"
#undef main
static unsigned Connected;
static VOID Pad2OpenShutdownChannel(UINT64 *P){(void)P;++Connected;}
#include "Pad2FirmwareLoad.h"
static unsigned Failure,Writes,Reads,Loads,ResourceQueries,ConfigQueries;
static UINT64 Pil[7],Sdam[2],Charger[57],Pmic[9],Proxy[2],Npa[20],Chip[16],Dtb[22],Scm[8],Smem[5];
static EFI_STATUS EFIAPI readOs(UINT8 P,UINT32 I,UINT8 O,UINT32 N,UINT8 *V){
 assert(P==0&&I==15&&O==30&&N==1);++Reads;
 if(Failure==12)return EFI_DEVICE_ERROR;
 if(Failure==15&&Reads==2)return EFI_DEVICE_ERROR;
 *V=Reads==1?(Failure==13?0:1):(Failure==14?1:0);return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI setOs(UINT32 V){assert(V==0&&Reads==1);++Writes;return Failure==16?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI loadOne(VOID *Data){
 UINT8 *C=Data;assert(Writes==1&&Reads==2&&Loads<2);UINT32 Id=Pad2FwLoad32(C+236);
 assert(Id==(Loads?1:36));assert(!CompareMem(C+156,&mPad2FwGuid,16));
 UINT8 Zero[64]={0};assert(!CompareMem(C+372,Zero,64));
 if(Failure!=20){++mPad2FwFileOpens;mPad2FwReadBytes+=4096;mPad2FwLastFile="adsp.mdt";}
 ++Loads;return (Failure==17&&Loads==1)||(Failure==18&&Loads==2)?EFI_LOAD_ERROR:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI context(UINT32 Id,VOID *Out){(void)Out;assert(Id==1||Id==36);return Failure==3?EFI_SUCCESS:EFI_NOT_FOUND;}
static EFI_STATUS EFIAPI rx(VOID *Data){UINT64 *P=Data;assert(P[0]==(((UINT64)480<<32)|2)&&P[3]==0x40000000);return Failure==4?EFI_SUCCESS:EFI_NOT_FOUND;}
static EFI_STATUS EFIAPI capability(VOID *P,UINT32 Id,UINT32 *Disabled){assert(P==Chip&&Id==5);*Disabled=Failure==5;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI query(CONST CHAR8 *Name,VOID **Out){assert(!strcmp(Name,ResourceQueries==0?"/vcs/vdd_lpi_mx":ResourceQueries==1?"/vcs/vdd_lpi_cx":"/icb/arbiter"));++ResourceQueries;*Out=Failure==6?NULL:(VOID *)1;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI cfg(CONST CHAR16 *Name,VOID *Out){
 assert(Scenario==0);EFI_STATUS S=config(Name,Out);assert(!S);++ConfigQueries;UINT8 *C=Out;
 EFI_GUID Basic={0xebd0a0a2,0xb9e5,0x4433,{0x87,0xc0,0x68,0xb6,0xb7,0x26,0x99,0xc7}};
 EFI_GUID Pg={0x36fe27e1,0x33e9,0x45ad,{0x98,0xda,0xc8,0x84,0x38,0xca,0x88,0x16}};
 memcpy(C+156,&Basic,16);if(Name[9]!='_'){memcpy(C+260,&Pg,16);C[258]=1;}
 if(Failure==7)C[140]=1;if(Failure==8)C[156]^=1;if(Failure==9)C[276]=1;
 if(Failure==10)C[260]^=1;if(Failure==11)C[258]^=1;
 return Failure==19?5:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI find(EFI_GUID *G,VOID *R,VOID **Out){
 (void)R;*Out=NULL;
 switch(G->Data1){
 case 0x3bfcf64d:return Failure==1?EFI_SUCCESS:EFI_NOT_FOUND;
 case 0x1f4f1da3:*Out=Pil;break;case 0x66bf5742:*Out=Sdam;break;
 case 0xae6ae96e:*Out=Charger;break;case 0x7429eb07:*Out=Pmic;break;
 case 0x36fe27e1:if(Failure==2)return EFI_NOT_FOUND;*Out=Proxy;break;
 case 0x79d6c870:*Out=Npa;break;case 0xb0760469:*Out=Chip;break;
 case 0x0389b776:*Out=Dtb;break;case 0x77ed108d:*Out=Scm;break;
 case 0xf4e5c7d0:*Out=Smem;break;default:assert(0);
 }return EFI_SUCCESS;
}
int main(void){
 Boot.LocateProtocol=find;Scenario=0;
 Pil[0]=0x10005;Pil[2]=(UINTN)loadOne;Pil[5]=(UINTN)context;Pil[6]=(UINTN)cfg;
 Sdam[0]=0x10002;Sdam[1]=(UINTN)readOs;Charger[0]=0x10026;Charger[56]=(UINTN)setOs;
 Pmic[0]=0x10009;Pmic[8]=1;Proxy[0]=0x10000;Proxy[1]=1;Npa[0]=0x10003;Npa[19]=(UINTN)query;
 Chip[15]=(UINTN)capability;Dtb[6]=Dtb[18]=Dtb[19]=Dtb[20]=Dtb[21]=1;Scm[7]=1;Smem[4]=(UINTN)rx;
 mPad2FwBytes=(VOID *)0x100000000ULL;
 for(Failure=0;Failure<21;++Failure){Stopped=Reads=Writes=Loads=Connected=ConfigQueries=ResourceQueries=0;
  int Result=setjmp(Stop);if(!Result){Pad2FwControlledLoad();assert(0);}
  if(!Failure){assert(Result==2&&Writes==1&&Reads==2&&Loads==2&&Connected==1);}
  else {assert(Result==1&&Stopped==1&&!Connected);
   if(Failure<=13||Failure==19)assert(Writes==0&&Loads==0);
   if(Failure>=14&&Failure<=16)assert(Writes==1&&Loads==0);
   if(Failure==20)assert(Writes==1&&Loads==1);
   if(Failure==17)assert(Writes==1&&Loads==1);
   if(Failure==18)assert(Writes==1&&Loads==2);
  }
 }
 puts("PASS:21 full loading-adapter cases; prerequisite failures cause no PMIC write; transition/load failures stop without retries or connection");
}
