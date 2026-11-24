#define PAD2_OS_BYTE_LOAD 1
#define main BytePolicyMain
#include "test-os-byte-policy.c"
#undef main
#include "Pad2FirmwareLoadPolicy.h"
#include "Pad2FirmwareCombinedPolicy.h"
static unsigned Loads,Connections,Progress;
static EFI_STATUS load(VOID *C,UINTN Index){(void)C;assert(W==1&&N==2&&D==2);assert(Index==Loads);Loads++;
 return (F==13&&Index==0)||(F==14&&Index==1)?EFI_LOAD_ERROR:EFI_SUCCESS;}
static EFI_STATUS connect(VOID *C){(void)C;assert(Loads==2&&W==1);Connections++;return F==15?EFI_NOT_READY:EFI_SUCCESS;}
static VOID progress(VOID *C,UINTN Step){(void)C;assert(Step==4+Progress);Progress++;}
int main(void){PAD2_OS_BYTE_OPS Byte={NULL,resolve,native,direct,writeZero};
 /* Null legacy setters intentionally prove combined path cannot invoke them. */
 PAD2_FW_LOAD_OPS Load={NULL,NULL,NULL,load,connect,progress};
 for(F=0;F<16;F++){R=W=N=D=Loads=Connections=Progress=0;UINTN Step=0;
 EFI_STATUS S=Pad2FwRunCombined(&Byte,&Load,&Step);assert((S==EFI_SUCCESS)==(F==0));
 if(F&&F<=12){assert(!Loads&&!Connections&&!Progress);}
 else if(F==13){assert(Loads==1&&!Connections&&Step==8);}
 else if(F==14){assert(Loads==2&&!Connections&&Step==9);}
 else {assert(Loads==2&&Connections==1&&Step==(F==15?10:11));}
 assert(W==(F&&F<=6?0:1));
 }
 puts("PASS:16 combined-sequence cases; no load before both verified readbacks; no later operation after failure; no legacy setter or retries");return 0;}
