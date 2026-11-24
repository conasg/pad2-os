from pathlib import Path
import subprocess
r=Path(__file__).parent
s=(r/'Pad2RamBoot.c').read_text();f=s[s.index('STATIC VOID Pad2CheckDebugReservations'):s.index('STATIC VOID Pad2BootMenu')]
h='''#include <stdint.h>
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
'''
t='''int main(void){
for(int test=0;test<4;test++){
count=2; entries[0]=(EFI_MEMORY_DESCRIPTOR){.PhysicalStart=0xafe5c0000ULL,.NumberOfPages=0x240};
entries[1]=(EFI_MEMORY_DESCRIPTOR){.PhysicalStart=0xafe800000ULL,.NumberOfPages=0x1800};
if(test==1) entries[0].Type=7;
if(test==2) entries[0].NumberOfPages--;
if(test==3){entries[0].NumberOfPages=0x1a40;count=1;}
int stopped=setjmp(failure);
if(!stopped) Pad2CheckDebugReservations();
if(!!stopped!=(test==1||test==2)){fprintf(stderr,"case %d failed\\n",test);return 1;}
}
puts("PASS: separate and merged reservations; reject allocatable and gapped maps");return 0;}
'''
(r/'test-reservations.c').write_text(h+f+t)
subprocess.run(['clang','-Wall','-Wextra','-fsanitize=address,undefined','-g',str(r/'test-reservations.c'),'-o',str(r/'test-reservations')],check=True)
subprocess.run([str(r/'test-reservations')],check=True)
