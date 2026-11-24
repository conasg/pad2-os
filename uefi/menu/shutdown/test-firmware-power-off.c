#include <Uefi.h>
#include <assert.h>
#include <stdio.h>
#include <setjmp.h>
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;static EFI_RUNTIME_SERVICES Runtime,*gRT=&Runtime;
static unsigned Sends,Stalls,Resets;static EFI_STATUS Reply;static BOOLEAN Returns;static jmp_buf Off;
static VOID Pad2Message(CHAR16 *M){(void)M;}
#include "Pad2FirmwarePowerOff.h"
static EFI_STATUS EFIAPI send(void){Sends++;return Reply;}
static EFI_STATUS EFIAPI stall(UINTN N){assert(N==1000000&&Sends==1&&Reply==EFI_SUCCESS);Stalls++;return EFI_SUCCESS;}
static VOID EFIAPI reset(EFI_RESET_TYPE T,EFI_STATUS S,UINTN N,VOID *D){assert(T==EfiResetShutdown&&!S&&!N&&!D&&Stalls==1);Resets++;if(!Returns)longjmp(Off,1);}
int main(void){UINT64 P[20]={0};Boot.Stall=stall;Runtime.ResetSystem=reset;
 assert(Pad2FwAcknowledgedPowerOff(NULL)==EFI_UNSUPPORTED);assert(Pad2FwAcknowledgedPowerOff(P)==EFI_UNSUPPORTED);P[0]=0x10009;assert(Pad2FwAcknowledgedPowerOff(P)==EFI_UNSUPPORTED);P[19]=(UINTN)send;
 EFI_STATUS Errors[]={EFI_NOT_READY,EFI_TIMEOUT,EFI_DEVICE_ERROR,EFI_ABORTED};
 for(unsigned I=0;I<4;I++){Sends=Stalls=Resets=0;Reply=Errors[I];assert(Pad2FwAcknowledgedPowerOff(P)==Reply&&Sends==1&&!Stalls&&!Resets);}
 Reply=EFI_SUCCESS;Sends=Stalls=Resets=0;Returns=TRUE;assert(Pad2FwAcknowledgedPowerOff(P)==EFI_DEVICE_ERROR&&Resets==1);
 Sends=Stalls=Resets=0;Returns=FALSE;if(!setjmp(Off)){Pad2FwAcknowledgedPowerOff(P);assert(0);}assert(Sends==1&&Resets==1);
 puts("PASS:9 acknowledgement/power-off cases; no reset on missing ABI or failed ACK; exact shutdown call after success; returned reset fails");return 0;}
