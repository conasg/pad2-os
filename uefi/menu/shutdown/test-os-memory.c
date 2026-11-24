#define main AdapterMain
#include "test-os-byte-adapter.c"
#undef main
static EFI_MEMORY_DESCRIPTOR Region;
static unsigned Mode,Calls;
static EFI_STATUS EFIAPI memory(UINTN *N,EFI_MEMORY_DESCRIPTOR *M,UINTN *K,UINTN *Stride,UINT32 *V){
 (void)K;(void)V;Calls++;*Stride=sizeof(*M);
 if(Mode==1)return EFI_DEVICE_ERROR;
 if(!M||Mode==2){*N=sizeof(*M);return EFI_BUFFER_TOO_SMALL;}
 if(Mode==3)return EFI_DEVICE_ERROR;
 if(Mode==4){*N=sizeof(*M);*Stride=1;return EFI_SUCCESS;}
 *N=sizeof(*M);*M=Region;return EFI_SUCCESS;
}
int main(void){Boot.GetMemoryMap=memory;Boot.AllocatePool=alloc;
 Region.PhysicalStart=0x10000;Region.NumberOfPages=1;Region.Type=EfiBootServicesData;
 assert(Pad2OsRange((VOID *)0x10ffc,4,4,FALSE)==EFI_SUCCESS); /* no inherited56-byte minimum */
 assert(Pad2OsRange((VOID *)0x10ffc,8,4,FALSE)!=EFI_SUCCESS);
 assert(Pad2OsRange((VOID *)0x10ffc,4,8,FALSE)!=EFI_SUCCESS);
 assert(Pad2OsRange(NULL,4,4,FALSE)!=EFI_SUCCESS);
 assert(Pad2OsRange((VOID *)0x10000,0,4,FALSE)!=EFI_SUCCESS);
 assert(Pad2OsRange((VOID *)0x10000,4,3,FALSE)!=EFI_SUCCESS);
 assert(Pad2OsRange((VOID *)(UINTN)(MAX_UINT64-3),8,4,FALSE)!=EFI_SUCCESS);
 Region.Type=EfiBootServicesCode;
 assert(Pad2OsRange((VOID *)0x10000,32,8,FALSE)!=EFI_SUCCESS);
 assert(Pad2OsRange((VOID *)0x10000,32,8,TRUE)==EFI_SUCCESS);
 Region.Attribute=EFI_MEMORY_RP;
 assert(Pad2OsRange((VOID *)0x10000,32,8,TRUE)!=EFI_SUCCESS);
 Region.Attribute=0;Region.Type=EfiMemoryMappedIO;
 assert(Pad2OsRange((VOID *)0x10000,32,8,TRUE)!=EFI_SUCCESS);
 Region.Type=EfiConventionalMemory;
 assert(Pad2OsRange((VOID *)0x10000,32,8,TRUE)!=EFI_SUCCESS);
 Region.Type=EfiBootServicesData;Region.NumberOfPages=MAX_UINT64;
 assert(Pad2OsRange((VOID *)0x10000,32,8,FALSE)!=EFI_SUCCESS);
 Region.NumberOfPages=1;
 for(Mode=1;Mode<=4;Mode++){Calls=0;assert(Pad2OsRange((VOID *)0x10000,32,8,FALSE)!=EFI_SUCCESS);assert(Calls<=4);}
 puts("PASS:17 memory range cases; exact lengths/alignment, code-only static records, RP/MMIO/free memory/overflow rejection, bounded map retries");
}
