#include <Uefi.h>
#include <assert.h>
#include <stdio.h>
#include "Pad2UsbOsRestorePolicy.h"
static unsigned Mode,Reads,Directs,Writes,Resolves;
static EFI_STATUS resolve(VOID *C){(void)C;Resolves++;return Mode==1?EFI_UNSUPPORTED:EFI_SUCCESS;}
static EFI_STATUS readNative(VOID *C,UINT8 *V){(void)C;Reads++;*V=Mode==10?1:Mode==11?2:Writes?1:0;if(Mode==4&&Writes)*V=0;return Mode==2||Mode==5&&Writes?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS readDirect(VOID *C,UINT8 *V,UINT32 *N){(void)C;Directs++;*V=Mode==10?1:Writes?1:0;*N=1;if(Mode==3)*N=0;if(Mode==7&&Writes)*N=0;if(Mode==8&&!Writes)*V=1;return Mode==6&&Writes?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS writeOne(VOID *C){(void)C;assert(Reads==1&&Directs==1&&!Writes);Writes++;return Mode==9?EFI_DEVICE_ERROR:EFI_SUCCESS;}
int main(void){PAD2_USB_OS_RESTORE_OPS O={NULL,resolve,readNative,readDirect,writeOne};unsigned count=0;
 for(Mode=0;Mode<12;++Mode)for(unsigned owned=0;owned<2;++owned)for(unsigned stopped=0;stopped<2;++stopped){
  Reads=Directs=Writes=Resolves=0;UINTN Step=0;EFI_STATUS S=Pad2UsbRestoreOsByte(&O,owned,stopped,&Step);
  assert((S==EFI_SUCCESS)==(owned&&stopped&&(Mode==0||Mode==10)));
  if(!owned||!stopped)assert(!Resolves&&!Reads&&!Directs&&!Writes&&Step==1);
  else{assert(Writes<=1);assert(Writes==(Mode==0||Mode==4||Mode==5||Mode==6||Mode==7||Mode==9));}
  if(!S)assert(Step==7);count++;
 }
 printf("PASS: %u OS-byte ownership/order/readback cases\n",count);
}
