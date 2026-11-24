#include <Uefi.h>
#include <Protocol/LoadedImage.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <setjmp.h>
#define CopyMem memcpy
#define CompareMem memcmp
#define FreePool free
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static EFI_GUID gEfiLoadedImageProtocolGuid;
static _Alignas(4096) UINT8 P[0x40000],T[0xa000],Desc[4096],Comm[4096];
#define TestConfig (T+0x71f0)
#define TestBus (T+0x7160)
static _Alignas(4096) UINT32 Caps[1024];static UINT64 Sdam[2],Charger[57];
static EFI_LOADED_IMAGE_PROTOCOL Pl,Tl;
static unsigned Failure;static jmp_buf End;
static VOID Pad2Stop(CHAR16 *M,EFI_STATUS S){(void)M;(void)S;longjmp(End,1);}
static VOID CpuDeadLoop(void){longjmp(End,2);}
static VOID Pad2Message(CHAR16 *S){(void)S;}
static UINTN UnicodeSPrint(CHAR16 *D,UINTN N,CONST CHAR16 *F,...){(void)D;(void)N;(void)F;return 0;}
static EFI_STATUS EFIAPI alloc(EFI_MEMORY_TYPE T,UINTN N,VOID **P){(void)T;*P=malloc(N);return *P?EFI_SUCCESS:EFI_OUT_OF_RESOURCES;}
static EFI_STATUS EFIAPI map(UINTN *N,EFI_MEMORY_DESCRIPTOR *M,UINTN *K,UINTN *Stride,UINT32 *V){
 (void)K;(void)V;*Stride=sizeof(*M);UINTN Size=5*sizeof(*M);
 if(!M||*N<Size){*N=Size;return EFI_BUFFER_TOO_SMALL;}*N=Size;memset(M,0,Size);
 const VOID *A[]={P,T,Desc,Comm,Caps};UINTN Pages[]={sizeof(P)/4096,sizeof(T)/4096,1,1,1};
 for(unsigned I=0;I<5;I++){M[I].PhysicalStart=(UINTN)A[I];M[I].NumberOfPages=Pages[I];M[I].Type=I<2?EfiBootServicesCode:EfiBootServicesData;}
 if(Failure==6)M[2].Type=EfiMemoryMappedIO;
 return EFI_SUCCESS;
}
#include "Pad2OsByte.h"
static EFI_STATUS EFIAPI locate(EFI_GUID *G,VOID *R,VOID **V){(void)G;(void)R;*V=T+0x7098;return Failure==1?EFI_NOT_FOUND:EFI_SUCCESS;}
static EFI_STATUS EFIAPI handles(EFI_LOCATE_SEARCH_TYPE S,EFI_GUID *G,VOID *K,UINTN *N,EFI_HANDLE **H){(void)S;(void)G;(void)K;
 *N=2;*H=malloc(2*sizeof(**H));(*H)[0]=(VOID *)1;(*H)[1]=(VOID *)2;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI handle(EFI_HANDLE H,EFI_GUID *G,VOID **V){(void)G;*V=H==(VOID *)1?(VOID *)&Pl:(VOID *)&Tl;return EFI_SUCCESS;}
static void q(void *P,UINT64 V){memcpy(P,&V,8);}static void w(void *P,UINT16 V){memcpy(P,&V,2);}
int main(void){Boot.GetMemoryMap=map;Boot.AllocatePool=alloc;Boot.LocateProtocol=locate;Boot.LocateHandleBuffer=handles;Boot.HandleProtocol=handle;
 for(Failure=0;Failure<20;Failure++){
 memset(P,0,sizeof(P));memset(T,0,sizeof(T));memset(Desc,0,sizeof(Desc));memset(TestBus,0,72);
 Pl.ImageBase=P;Pl.ImageSize=sizeof(P);Tl.ImageBase=T;Tl.ImageSize=sizeof(T);
 Sdam[1]=(UINTN)P+0x3610;Charger[56]=(UINTN)P+0x28228;
 q(T+0x7098,0x10003);q(T+0x70a0,(UINTN)T+0x13ec);q(T+0x70a8,(UINTN)T+0x14ac);
 const UINT8 Stub[]={0xe0,3,0x1f,0x2a,0xc0,3,0x5f,0xd6};memcpy(P+0x22d84,Stub,8);memcpy(T+0x154c,Stub,8);
 P[0x3d9dd]=T[0x72e8]=1;q(P+0x3ea30,(UINTN)T+0x7098);q(P+0x3e248,(UINTN)Desc);
 q(Desc,(UINTN)Comm);q(Desc+8,(UINTN)P+0x37e5c);q(Desc+24,(UINTN)Caps);Desc[16]=16;
 w(P+0x37e5c,0x100);w(P+0x37e5e,0x40);w(Desc+32,0x8000);Caps[15]=32;
 q(Comm,2);q(T+0x7658,(UINTN)TestConfig);q(T+0x7210,(UINTN)TestConfig);TestConfig[18]=2;q(TestConfig+24,(UINTN)TestBus);
 switch(Failure){case 2:Charger[56]++;break;case 3:T[0x7098]++;break;case 4:P[0x22d84]++;break;
 case 5:P[0x3d9dc]=1;break;case 7:q(Desc+8,1);break;case 8:Desc[16]=15;break;case 9:Caps[15]=30;break;
 case 10:q(Comm,16);break;case 11:w(Desc+32,0xff00);break;case 12:TestConfig[18]=0;break;case 13:TestBus[23]=1;break;
 case 14:q(P+0x3ea30,1);break;case 15:T[0x72e8]=0;break;case 16:w(P+0x37e5c,0x200);break;case 17:q(T+0x7658,(UINTN)Desc);break;case 18:q(TestConfig+24,(UINTN)Desc);break;case 19:q(T+0x7210,0);break;}
 PAD2_OS_BYTE C={0};C.Sdam=Sdam;C.Charger=Charger;EFI_STATUS S=Pad2OsResolve(&C);
 assert((S==EFI_SUCCESS)==(Failure==0));if(!Failure)assert(C.Slave==2&&C.Address==0x8f5e);
 }
 puts("PASS:20 production target/transport guard cases; unknown routes, mappings, identities and bounds rejected");return 0;}
