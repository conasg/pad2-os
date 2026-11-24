#include <Uefi.h>
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;
static unsigned Cleanups,Exits,Checksums,Mode,Stops;
static UINTN MapKey;static jmp_buf Halt;
static VOID Pad2Stop(CHAR16 *M,EFI_STATUS S){(void)M;assert(EFI_ERROR(S));Stops++;longjmp(Halt,1);}
#include "Pad2UsbHandoff.h"
static EFI_STATUS EFIAPI crc(VOID *Data,UINTN Size,UINT32 *Result){
 assert(Data==gBS&&Size==sizeof(*gBS)&&gBS->Hdr.CRC32==0);Checksums++;
 if(Mode==3||Mode==4&&Checksums>1)return EFI_DEVICE_ERROR;
 *Result=0x12340000+Checksums;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI originalExit(EFI_HANDLE Image,UINTN Key){assert(Image==(VOID *)0x1234);Exits++;return Key==MapKey?EFI_SUCCESS:EFI_INVALID_PARAMETER;}
static EFI_STATUS EFIAPI cleanup(VOID *Context){assert(Context==(VOID *)0x6789);Cleanups++;assert(Exits==0);MapKey++;
 if(Mode==1)return EFI_DEVICE_ERROR;
 if(Mode==2)gBS->ExitBootServices=originalExit;
 if(Mode==5)gBS->ExitBootServices((VOID *)0x1234,MapKey);
 return EFI_SUCCESS;
}
static void reset(void){memset(&Boot,0,sizeof(Boot));Boot.Hdr.HeaderSize=sizeof(Boot);Boot.Hdr.CRC32=99;Boot.CalculateCrc32=crc;Boot.ExitBootServices=originalExit;
 mPad2UsbOriginalExit=NULL;mPad2UsbCleanup=NULL;mPad2UsbCleanupContext=NULL;mPad2UsbExitArmed=mPad2UsbCleaning=FALSE;Cleanups=Exits=Checksums=Stops=0;MapKey=10;}
int main(void){unsigned cases=0;
 for(Mode=0;Mode<=5;++Mode)for(unsigned returned=0;returned<2;++returned){
  reset();EFI_STATUS S=Pad2UsbArmHandoff(cleanup,(VOID *)0x6789);
  if(Mode==3){assert(S==EFI_DEVICE_ERROR&&!mPad2UsbExitArmed&&Boot.ExitBootServices==originalExit&&Boot.Hdr.CRC32==99);cases++;continue;}
  assert(S==EFI_SUCCESS&&Boot.ExitBootServices==Pad2UsbExit&&Boot.Hdr.CRC32==0x12340001);
  assert(Pad2UsbArmHandoff(cleanup,NULL)==EFI_ALREADY_STARTED);
  if(!setjmp(Halt)){
   if(returned)Pad2UsbChildReturned();
   else{UINTN OldKey=MapKey;assert(Boot.ExitBootServices((VOID *)0x1234,OldKey)==EFI_INVALID_PARAMETER);assert(!Exits);assert(Boot.ExitBootServices((VOID *)0x1234,MapKey)==EFI_SUCCESS);}
   assert(Mode==0&&!mPad2UsbExitArmed&&Boot.ExitBootServices==originalExit&&Cleanups==1&&Checksums==2&&MapKey==11);
   Pad2UsbChildReturned();assert(Cleanups==1);
  }else assert(Mode&&Stops==1&&Cleanups==(Mode==5?1:1)&&!Exits);
  cases++;
 }
 Mode=0;reset();Boot.Hdr.HeaderSize--;assert(Pad2UsbArmHandoff(cleanup,NULL)==EFI_UNSUPPORTED);assert(Boot.ExitBootServices==originalExit&&!Checksums&&!Cleanups);cases++;
 reset();assert(Pad2UsbArmHandoff(NULL,NULL)==EFI_UNSUPPORTED);cases++;
 reset();Boot.CalculateCrc32=NULL;assert(Pad2UsbArmHandoff(cleanup,NULL)==EFI_UNSUPPORTED);cases++;
 reset();Boot.ExitBootServices=Pad2UsbExit;assert(Pad2UsbArmHandoff(cleanup,NULL)==EFI_UNSUPPORTED);cases++;
 printf("PASS: %u EFI handoff/return/fault cases\n",cases);
}
