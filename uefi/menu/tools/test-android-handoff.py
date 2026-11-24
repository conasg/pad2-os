#!/usr/bin/env python3
"""Run the production Android handoff C function against host memory/services.

Models CurrentEL, cache/jump operations and translates the address origin; never invokes tablet/device tools.
Tests actual memory guards, copy/zero and ExitBootServices retry/stop control flow.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

PREFIX = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <sys/mman.h>
typedef uint64_t UINT64, EFI_STATUS;
typedef uint32_t UINT32;
typedef uint8_t UINT8;
typedef size_t UINTN;
typedef void VOID;
typedef void *EFI_HANDLE;
#define STATIC static
#define CONST const
#define EFI_SUCCESS 0ULL
#define EFI_INVALID_PARAMETER 0x8000000000000002ULL
#define EFI_UNSUPPORTED 0x8000000000000003ULL
#define EFI_BUFFER_TOO_SMALL 0x8000000000000005ULL
#define EFI_DEVICE_ERROR 0x8000000000000007ULL
#define EFI_OUT_OF_RESOURCES 0x8000000000000009ULL
#define EFI_COMPROMISED_DATA 0x8000000000000021ULL
#define EFI_ERROR(s) (((int64_t)(s))<0)
typedef struct {UINT32 Type,Pad;UINT64 PhysicalStart,VirtualStart,NumberOfPages,Attribute;} EFI_MEMORY_DESCRIPTOR;
#include "Pad2Payload.h"
static UINTN gHostTarget;
#undef PAD2_WINDOW_END
#define PAD2_WINDOW_END (gHostTarget+0x10000000ULL)
static PAD2_RAM_HEADER header,*mPad2Header=&header;
static UINT8 *mPad2Base,*mAndroidInitrd;
static UINTN mAndroidInitrdBytes;
static VOID *mAndroidFdt;
static UINT64 mSavedFdtBytes,gMockEl;
static EFI_HANDLE gImageHandle=(void*)1;
static jmp_buf escape;
static unsigned test,mapCalls,exitCalls,jumped,firstExit,allocations,messages,lastStage;
static UINT64 lastKey,lastStatus;
static void *allocation;
static void Pad2Stop(const void *label,EFI_STATUS status){(void)label;lastStatus=status;longjmp(escape,2);}
static void CpuDeadLoop(void){longjmp(escape,1);}
static void Pad2Trace(UINTN stage,UINT64 value){lastStage=(unsigned)stage;lastStatus=value;}
static void Pad2Message(const void *text){(void)text;assert(!firstExit);++messages;}
static void *AllocatePool(UINTN bytes){assert(!firstExit);++allocations;if(test==7)return NULL;return allocation=malloc(bytes);}
static void CopyMem(void *to,const void *from,UINTN bytes){memcpy(to,from,bytes);}
static void ZeroMem(void *to,UINTN bytes){memset(to,0,bytes);}
static int CompareMem(const void *a,const void *b,UINTN bytes){return memcmp(a,b,bytes);}
static void WriteBackInvalidateDataCacheRange(void *address,UINTN bytes){(void)address;(void)bytes;assert(!firstExit);}
static void Pad2JumpAndroid(UINTN entry,UINTN fdt){
 assert(entry==gHostTarget && fdt==(UINTN)mAndroidFdt && firstExit);
 jumped=1;longjmp(escape,3);
}
static EFI_STATUS GetMap(UINTN *bytes,EFI_MEMORY_DESCRIPTOR *map,UINTN *key,UINTN *stride,UINT32 *version){
 ++mapCalls;*stride=sizeof(*map);*version=1;*key=++lastKey;
 if(!map){*bytes=3*sizeof(*map);if(test==6)return EFI_DEVICE_ERROR;if(test==8)*stride=0;return EFI_BUFFER_TOO_SMALL;}
 if(test==4 && firstExit)return EFI_BUFFER_TOO_SMALL;
 if(test==5)return EFI_DEVICE_ERROR;
 assert(*bytes>=3*sizeof(*map));*bytes=3*sizeof(*map);memset(map,0,*bytes);return EFI_SUCCESS;
}
static EFI_STATUS ExitServices(EFI_HANDLE image,UINTN key){
 assert(image==gImageHandle && key==lastKey);firstExit=1;++exitCalls;
 if(test==2)return EFI_INVALID_PARAMETER;
 if(test==3)return EFI_DEVICE_ERROR;
 if((test==1 || test==4) && exitCalls==1)return EFI_INVALID_PARAMETER;
 return EFI_SUCCESS;
}
static struct {EFI_STATUS (*GetMemoryMap)(UINTN*,EFI_MEMORY_DESCRIPTOR*,UINTN*,UINTN*,UINT32*);EFI_STATUS (*ExitBootServices)(EFI_HANDLE,UINTN);} services={GetMap,ExitServices},*gBS=&services;
'''

SUFFIX = r'''
int main(void){
 /* Affine translation of the 256 MiB native window into ordinary host RAM. */
 void *window=mmap(NULL,0x10000000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
 if(window==MAP_FAILED){perror("mmap");return 2;}
 const UINTN target=(UINTN)window;gHostTarget=target;
 for(test=0;test<23;++test){
  mapCalls=exitCalls=jumped=firstExit=allocations=messages=lastStage=0;lastKey=lastStatus=0;allocation=NULL;
  memset(&header,0,sizeof(header));mPad2Base=(UINT8*)(target+0x880000);
  header.AndroidOffset=0x6000000;header.AndroidSize=0x20000;
  UINT8 *source=mPad2Base+header.AndroidOffset;
  memset(source,0x5a,header.AndroidSize);memset((void*)target,0xcc,0x40000);
  UINT64 offset=0,span=0x40000,flags=0;UINT32 magic=0x644d5241;
  memcpy(source+8,&offset,8);memcpy(source+16,&span,8);memcpy(source+24,&flags,8);memcpy(source+56,&magic,4);
  gMockEl=4;mAndroidFdt=(void*)(target+0xa000000);mSavedFdtBytes=0x1000;
  mAndroidInitrd=(UINT8*)(target+0xf000000);mAndroidInitrdBytes=0x100000;
  if(test==9)gMockEl=8;
  if(test==10)source[56]=0;
  if(test==11){offset=0x80000;memcpy(source+8,&offset,8);}
  if(test==12){flags=1;memcpy(source+24,&flags,8);}
  if(test==13){span=header.AndroidSize-1;memcpy(source+16,&span,8);}
  if(test==14)mAndroidFdt=(void*)(target+0x1000);
  if(test==15)mAndroidInitrd=(UINT8*)(target+0x1000);
  if(test==16)mSavedFdtBytes=0x200001;
  if(test==17)mAndroidInitrdBytes=0x4000001;
  if(test==18){header.AndroidOffset=0;memcpy(mPad2Base,source,128);span=0x1000000;memcpy(mPad2Base+16,&span,8);}
  if(test==19)mAndroidFdt=(void*)(target+0x10000000-512);
  if(test==20)mAndroidInitrd=(UINT8*)(target+0x10000000-512);
  if(test==21){span=0x4000001;memcpy(source+16,&span,8);}
  if(test==22)header.AndroidSize=63;
  int result=setjmp(escape);
  if(!result){Pad2BootAndroidNative();assert(!"handoff returned");}
  if(test==0 || test==1){
   assert(jumped && result==3 && exitCalls==(test==0?1U:2U));
   assert(memcmp((void*)target,source,header.AndroidSize)==0);
   for(UINTN i=header.AndroidSize;i<0x40000;++i)assert(((UINT8*)target)[i]==0);
  }else{
   assert(!jumped);
   if(test==2)assert(exitCalls==3 && mapCalls==4 && lastStage==0xe7);
   if(test==3)assert(exitCalls==1 && lastStage==0xe6);
   if(test==4)assert(exitCalls==1 && mapCalls==3 && lastStage==0xe5 && allocations==1);
   if(test==5)assert(exitCalls==0 && lastStage==0xe5);
   if(test>=6)assert(exitCalls==0 && result==2);
   if(test>=9)assert(!allocations && !messages && ((UINT8*)target)[0]==0xcc);
  }
  free(allocation);
 }
 assert(munmap(window,0x10000000)==0);
 puts("PASS: 23 production handoff cases; memory guards, copy/zero, exit retries and stop paths; no forbidden post-exit service calls");
 return 0;
}
'''


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output-dir',type=Path,required=True)
    args=p.parse_args()
    menu=Path(__file__).resolve().parent.parent
    source=(menu/'Pad2RamBoot.c').read_text()
    function=source[source.index('STATIC VOID Pad2BootAndroidNative'):source.index('// Refuse Linux/Android handoff')]
    probe='  __asm__ volatile("mrs %0, CurrentEL" : "=r"(El));'
    if function.count(probe)!=1:raise ValueError('unexpected CurrentEL probe')
    modeled=function.replace(probe,'  El=gMockEl; /* Host-only model of CurrentEL. */')
    origin='  CONST UINT64 Target = 0xA8000000ULL;'
    if modeled.count(origin)!=1:raise ValueError('unexpected native target')
    modeled=modeled.replace(origin,'  CONST UINT64 Target = gHostTarget; /* Affine host address translation. */')
    args.output_dir.mkdir(parents=True,exist_ok=False)
    c=args.output_dir/'test-android-handoff.c';exe=args.output_dir/'test-android-handoff'
    c.write_text(PREFIX+modeled+SUFFIX)
    subprocess.run(['cc','-std=c11','-D_DARWIN_C_SOURCE','-D_DEFAULT_SOURCE','-Wall','-Wextra','-Werror',
                    '-Wno-unused-function','-fsanitize=address,undefined','-I',str(menu),str(c),'-o',str(exe)],check=True)
    result=subprocess.run([str(exe.resolve())],check=True,text=True,capture_output=True)
    report={'scope':__doc__,'productionFunctionSHA256':hashlib.sha256(function.encode()).hexdigest(),
            'hostOnlyReplacement':'CurrentEL read modeled; address origin translated into host RAM; cache operations and final jump stubbed',
            'result':result.stdout.strip(),'sanitizers':['address','undefined']}
    (args.output_dir/'result.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__=='__main__':main()
