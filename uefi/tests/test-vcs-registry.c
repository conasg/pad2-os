#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
typedef uint64_t UINT64;typedef uint32_t UINT32;typedef uint8_t UINT8;typedef size_t UINTN;typedef int BOOLEAN;typedef void VOID;
#define STATIC static
#define CONST const
#define TRUE 1
#define FALSE 0
#define CopyMem memcpy
#include "Pad2VcsRegistry.h"
int main(void){
 UINT64 m[32]={0},p[32]={0};
 struct{UINT64 fn;UINT32 count,pad;UINT64 ids;} entry={0,1,0,0};
 UINT32 id=0x123;entry.ids=(UINT64)(uintptr_t)&id;
 UINT64 entries=(UINT64)(uintptr_t)&entry;
 struct{UINT32 count,pad;UINT64 entries;} list={1,0,(UINT64)(uintptr_t)&entries};
 assert(Pad2VcsRegistryClear(m,p));
 for(int i=0;i<32;i++){
  memset(m,0,sizeof(m));m[i]=(UINT64)(uintptr_t)&list;
  id=0x123;assert(Pad2VcsRegistryClear(m,p));
  id=0x02000163;assert(!Pad2VcsRegistryClear(m,p));
 }
 id=0x123;memset(m,0,sizeof(m));m[31]=(UINT64)(uintptr_t)&list;
 list.count=257;assert(!Pad2VcsRegistryClear(m,p));list.count=1;
 entry.count=257;assert(!Pad2VcsRegistryClear(m,p));entry.count=1;
 list.entries=0;assert(!Pad2VcsRegistryClear(m,p));list.entries=(UINT64)(uintptr_t)&entries;
 entry.ids=0;assert(!Pad2VcsRegistryClear(m,p));entry.ids=(UINT64)(uintptr_t)&id;
 entries=0;assert(!Pad2VcsRegistryClear(m,p));entries=(UINT64)(uintptr_t)&entry;
 for(int i=0;i<32;i++)m[i]=(UINT64)(uintptr_t)&list;
 assert(!Pad2VcsRegistryClear(m,p));memset(m,0,sizeof(m));
 for(int i=0;i<32;i++)p[i]=1;
 assert(!Pad2VcsRegistryClear(m,p));
 puts("PASS: empty, 32 occupied positions with/without duplicate, malformed counts/pointers, both capacity limits (72 cases)");
}
