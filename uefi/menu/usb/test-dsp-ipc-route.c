#include <Uefi.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CopyMem memcpy
#define CompareMem memcmp
#include "Pad2DspIpcRoute.h"
static UINT8 Image[0x9000],Original[0x9000],Pin[256];
static void put64(UINTN At,UINT64 V){memcpy(Image+At,&V,8);}
static void reset(void){memcpy(Image,Original,sizeof(Image));put64(0x75c0,(UINTN)Image+0x7520);put64(0x7538,(UINTN)Image+0x7110);put64(0x7530,0x406000);}
static EFI_STATUS check(UINTN Bytes){UINT64 E,A;UINT32 L,I;EFI_STATUS S=Pad2DspIpcRoute(Image,Bytes,Pin,&E,&A,&L,&I);
 if(S==EFI_SUCCESS)assert(E==0x406000&&A==E&&L==8&&I==6);return S;}
int main(void){
 char Path[4096];char *Slash;
 snprintf(Path,sizeof(Path),"%s",__FILE__);Slash=strrchr(Path,'/');assert(Slash);*Slash=0;
 strcat(Path,"/../../Binaries-eea/QcomPkg/Drivers/IPCCDxe/IPCCDxe.efi");
 FILE *F=fopen(Path,"rb");assert(F);assert(fread(Original,1,sizeof(Original),F)==sizeof(Original));assert(fgetc(F)==EOF);fclose(F);
 memcpy(Pin,Original+0x7110,sizeof(Pin));reset();assert(check(sizeof(Image))==EFI_SUCCESS);
 unsigned Cases=1;
 /* Every byte of the immutable table and protocol header is independently guarded. */
 for(UINTN At=0x7110;At<0x7210;++At){reset();Image[At]^=1;assert(check(sizeof(Image))==EFI_COMPROMISED_DATA);Cases++;}
 for(UINTN At=0x7520;At<0x7528;++At){reset();Image[At]^=1;assert(check(sizeof(Image))==EFI_COMPROMISED_DATA);Cases++;}
 UINTN Fields[]={0x75c0,0x75c8,0x75cc,0x7528,0x7538,0x7530};
 for(UINTN I=0;I<sizeof(Fields)/sizeof(*Fields);++I){reset();Image[Fields[I]]^=1;assert(check(sizeof(Image))==EFI_COMPROMISED_DATA);Cases++;}
 reset();put64(0x7530,0x408000);assert(check(sizeof(Image))==EFI_COMPROMISED_DATA);Cases++;
 reset();assert(check(sizeof(Image)-1)==EFI_COMPROMISED_DATA);Cases++;
 reset();assert(check(sizeof(Image)+1)==EFI_COMPROMISED_DATA);Cases++;
 printf("PASS DSP IPC route: %u cases; native pinned client8 maps physical index6, no MMIO writes\n",Cases);
}
