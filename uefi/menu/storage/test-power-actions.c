#include <assert.h>
#include <stddef.h>
#include <string.h>
#define STATIC static
#define CONST const
typedef char CHAR8;
typedef size_t UINTN;
typedef unsigned EFI_STATUS;
enum { EfiResetCold, EfiResetWarm, EfiResetShutdown };
#define EFI_SUCCESS 0
#define EFI_INVALID_PARAMETER 2
#define EFI_DEVICE_ERROR 7
static unsigned Calls, Type;
static void Reset(unsigned type,EFI_STATUS status,UINTN size,void *data) {
  ++Calls;Type=type;assert(status==0 && size==0 && data==NULL);
}
static struct { void (*ResetSystem)(unsigned,EFI_STATUS,UINTN,void *); } Runtime={Reset}, *gRT=&Runtime;
#include "Pad2PowerActions.h"
int main(void) {
  assert(!strcmp(Pad2PowerLabel(0),"Reboot"));
  assert(!strcmp(Pad2PowerLabel(1),"Shut down"));
  assert(Pad2RunPowerAction(0)==EFI_DEVICE_ERROR && Calls==1 && Type==EfiResetCold);
  assert(Pad2RunPowerAction(1)==EFI_DEVICE_ERROR && Calls==2 && Type==EfiResetShutdown);
  assert(Pad2RunPowerAction(2)==EFI_INVALID_PARAMETER && Calls==2);
  assert(Pad2RunPowerAction((UINTN)-1)==EFI_INVALID_PARAMETER && Calls==2);
}
