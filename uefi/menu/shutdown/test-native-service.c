#define main DeferredMain
#include "test-vcs-deferred.c"
#undef main
static unsigned Case,MapCalls;
static UINT8 *HobAddress;
static EFI_STATUS EFIAPI pool(EFI_MEMORY_TYPE T,UINTN N,VOID **P){(void)T;*P=malloc(N);return *P?EFI_SUCCESS:EFI_OUT_OF_RESOURCES;}
static EFI_STATUS EFIAPI map(UINTN *N,EFI_MEMORY_DESCRIPTOR *D,UINTN *Key,UINTN *Stride,UINT32 *Version){
 ++MapCalls;*Key=1;*Stride=sizeof(*D);*Version=1;
 if(Case==20)return EFI_DEVICE_ERROR;
 if(!D || Case==21 || (Case==22&&MapCalls==2)){*N=sizeof(*D);return EFI_BUFFER_TOO_SMALL;}
 assert(*N>=sizeof(*D));*N=sizeof(*D);memset(D,0,sizeof(*D));
 D->Type=Case==16?EfiMemoryMappedIO:EfiBootServicesData;
 D->PhysicalStart=(UINTN)HobAddress-4000;D->NumberOfPages=1;
 if(Case==17)D->PhysicalStart=(UINTN)HobAddress+4096;
 if(Case==18)D->Attribute=EFI_MEMORY_RP;
 if(Case==19)*Stride=1;
 return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI nativeLocate(EFI_GUID *G,VOID *R,VOID **P){(void)G;(void)R;
 *P=(Case==0||Case==3||Case==10||Case==11)?Native:NULL;
 return Case==3?EFI_DEVICE_ERROR:Case==0||Case==10||Case==11?EFI_SUCCESS:EFI_NOT_FOUND;}
int main(void){
 _Alignas(4096) UINT8 Page[4096];UINT8 *Hob=Page+4000;HobAddress=Hob;EFI_CONFIGURATION_TABLE Table;
 EFI_GUID Hg={0x7739f24c,0x93d7,0x11d4,{0x9a,0x3a,0x00,0x90,0x27,0x3f,0xc1,0x4d}};
 EFI_GUID Sg={0x8ec2bd8d,0x56d7,0x49ef,{0x87,0x96,0x63,0x17,0x78,0xf8,0xeb,0xf8}};
 Boot.LocateProtocol=nativeLocate;Boot.GetMemoryMap=map;Boot.AllocatePool=pool;
 for(Case=0;Case<24;Case++){
  MapCalls=0;memset(Page,0,sizeof(Page));UINT16 Type=1,Len=56;memcpy(Hob,&Type,2);memcpy(Hob+2,&Len,2);
  UINT64 End=(UINTN)Hob+88;memcpy(Hob+48,&End,8);
  Type=4;Len=32;memcpy(Hob+56,&Type,2);memcpy(Hob+58,&Len,2);memcpy(Hob+64,&Sg,16);
  UINT64 Ptr=(UINTN)Native;memcpy(Hob+80,&Ptr,8);Type=0xffff;Len=8;memcpy(Hob+88,&Type,2);memcpy(Hob+90,&Len,2);
  Table.VendorGuid=Hg;Table.VendorTable=Hob;System.NumberOfTableEntries=1;System.ConfigurationTable=&Table;
  Native[9]=(UINTN)NativeSub;NativeSub[4]=1;
  if(Case==2)System.NumberOfTableEntries=0;
  if(Case==4)Hob[64]^=1;
  if(Case==5)Hob[58]=0;
  if(Case==6)Hob[58]=24;
  if(Case==7)memset(Hob+80,0,8);
  if(Case==8)memset(Hob+48,0,8);
  if(Case==9)Hob[2]=8;
  if(Case==10||Case==12)Native[9]=0;
  if(Case==11||Case==13)NativeSub[4]=0;
  if(Case==14){UINT64 OldEnd=0x90001000;memcpy(Hob+48,&OldEnd,8);}
  if(Case==15)Hob[90]=0; /* malformed end after an otherwise valid match */
  if(Case==23)Hob[58]=40; /* matching record consumes the end marker */
  int R=setjmp(Stop);if(!R){Pad2CheckNativeService();R=2;}
  assert(R==((Case==0||Case==1||Case==8||Case==14||Case==22)?2:1));
 }
 puts("PASS:24 native-service scenarios; relocated/stale PHIT addresses, current memory bounds, map growth/failures, malformed trailing records");
}
