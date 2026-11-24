#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <stdio.h>
typedef uint64_t UINT64; typedef uint32_t UINT32; typedef uint8_t UINT8;
typedef size_t UINTN; typedef int EFI_STATUS;
#define CONST const
#define STATIC static
#define VOID void
#define EFI_BUFFER_TOO_SMALL 1
#define EFI_COMPROMISED_DATA 2
#define EFI_OUT_OF_RESOURCES 3
#define EFI_ERROR(s) ((s)!=0)
#define EfiReservedMemoryType 0
#define EFI_PAGES_TO_SIZE(n) ((n)*4096ULL)
typedef struct {uint32_t Type,Pad; uint64_t PhysicalStart,VirtualStart,NumberOfPages,Attribute;} EFI_MEMORY_DESCRIPTOR;
static EFI_MEMORY_DESCRIPTOR entries[5]; static size_t count;
static jmp_buf failure;
static void Pad2Stop(const void *label,int status){(void)label;(void)status;longjmp(failure,1);}
#define AllocatePool malloc
#define FreePool free
static int getmap(size_t *bytes,EFI_MEMORY_DESCRIPTOR *out,size_t *key,size_t *stride,uint32_t *version){
*stride=sizeof(*out);*key=1;*version=1;
if(!out || *bytes<count*sizeof(*out)){*bytes=count*sizeof(*out);return 1;}
*bytes=count*sizeof(*out);memcpy(out,entries,*bytes);return 0;}
static struct {int (*GetMemoryMap)(size_t*,EFI_MEMORY_DESCRIPTOR*,size_t*,size_t*,uint32_t*);} services={getmap},*gBS=&services;
STATIC VOID Pad2CheckDebugReservations(VOID) {
  EFI_MEMORY_DESCRIPTOR *Map = NULL;
  UINTN Bytes=0, Key=0, Stride=0;
  UINT32 Version=0;
  EFI_STATUS Status;
  CONST UINT64 Starts[2]={0xAFE5C0000ULL,0xAFE800000ULL};
  CONST UINT64 Ends[2]={0xAFE800000ULL,0xB00000000ULL};
  Status=gBS->GetMemoryMap(&Bytes,NULL,&Key,&Stride,&Version);
  if(Status!=EFI_BUFFER_TOO_SMALL || Stride<sizeof(EFI_MEMORY_DESCRIPTOR) || Bytes>0x100000)
    Pad2Stop(L"Reservation map size",EFI_COMPROMISED_DATA);
  Bytes+=16*Stride;
  Map=AllocatePool(Bytes);
  if(!Map) Pad2Stop(L"Reservation map allocation",EFI_OUT_OF_RESOURCES);
  Status=gBS->GetMemoryMap(&Bytes,Map,&Key,&Stride,&Version);
  if(EFI_ERROR(Status)) Pad2Stop(L"Reservation map",Status);
  for(UINTN Region=0;Region<2;++Region) {
    UINT64 Cursor=Starts[Region];
    while(Cursor<Ends[Region]) {
      UINT64 Next=Cursor;
      for(UINTN Offset=0;Offset+Stride<=Bytes;Offset+=Stride) {
        EFI_MEMORY_DESCRIPTOR *D=(VOID *)((UINT8 *)Map+Offset);
        UINT64 End=D->PhysicalStart+EFI_PAGES_TO_SIZE(D->NumberOfPages);
        if(D->PhysicalStart<=Cursor && End>Cursor && D->Type==EfiReservedMemoryType)
          Next=End<Ends[Region]?End:Ends[Region];
      }
      if(Next==Cursor) Pad2Stop(L"High DDR reservation missing",EFI_COMPROMISED_DATA);
      Cursor=Next;
    }
  }
  FreePool(Map);
}

int main(void){
for(int test=0;test<4;test++){
count=2; entries[0]=(EFI_MEMORY_DESCRIPTOR){.PhysicalStart=0xafe5c0000ULL,.NumberOfPages=0x240};
entries[1]=(EFI_MEMORY_DESCRIPTOR){.PhysicalStart=0xafe800000ULL,.NumberOfPages=0x1800};
if(test==1) entries[0].Type=7;
if(test==2) entries[0].NumberOfPages--;
if(test==3){entries[0].NumberOfPages=0x1a40;count=1;}
int stopped=setjmp(failure);
if(!stopped) Pad2CheckDebugReservations();
if(!!stopped!=(test==1||test==2)){fprintf(stderr,"case %d failed\n",test);return 1;}
}
puts("PASS: separate and merged reservations; reject allocatable and gapped maps");return 0;}
