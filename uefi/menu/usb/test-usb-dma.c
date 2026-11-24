#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Pad2UsbDma.h"
static unsigned Mode,Allocations,Frees,Fences;static void *LastAllocation;
static uint64_t allocate(void *C,uintptr_t Owner,size_t Pages,void **Out){(void)C;assert(Owner==1||Owner==2);Allocations++;if(Mode==1)return PAD2_DMA_NOMEM;if(Mode==2){*Out=NULL;return 0;}void *B=aligned_alloc(4096,(Pages+1)*4096);assert(B);memset(B,0xdd,(Pages+1)*4096);LastAllocation=B;*Out=Mode==3?(char *)B+1:B;return 0;}
static uint64_t release(void *C,uintptr_t Owner,size_t Pages,void *B){(void)C;assert(Owner==1||Owner==2);assert(Fences&&Pages);Frees++;if(Mode==4)return PAD2_DMA_DEVICE;memset(B,0xee,Pages*4096);free(B);LastAllocation=NULL;return 0;}
static void discard_cache(PAD2_DMA_STATE *S){
 for(unsigned I=0;I<PAD2_DMA_SLOTS;++I)free((void *)S->Slot[I].Bounce);
}
static void fence(void *C){(void)C;Fences++;}
int main(void){PAD2_DMA_STATE S={0};PAD2_DMA_OPS O={0,allocate,release,fence};unsigned Cases=0;const size_t Sizes[]={1,8,18,511,4095,4096,4097,8193};
 for(unsigned Op=0;Op<2;++Op)for(unsigned I=0;I<sizeof(Sizes)/sizeof(*Sizes);++I){size_t N=Sizes[I],N0=N;unsigned char *G=malloc(N+32),*H=G+16;memset(G,0xa5,N+32);uint64_t D=0;void *M=NULL;Fences=0;assert(!Pad2DmaMap(&S,&O,1,Op,H,&N,&D,&M));assert(N==N0&&D!=(uintptr_t)H&&M&&Fences==1);unsigned char *B=(void *)(uintptr_t)D;assert(!memcmp(B,H,N));memset(B,0x3c,N>8?8:N);assert(H[0]==0xa5);assert(!Pad2DmaUnmap(&S,&O,1,M)&&Fences==2);for(size_t J=0;J<N;++J)assert(H[J]==(Op==1&&J<8?0x3c:0xa5));for(unsigned J=0;J<16;++J)assert(G[J]==0xa5&&G[N+16+J]==0xa5);assert(Pad2DmaUnmap(&S,&O,1,M)==PAD2_DMA_INVALID);free(G);Cases++;}
 /* Reproduce the meaningful descriptor ownership boundary: no early cached
  * host visibility; native uncached DMA bytes become visible at Unmap. */
 unsigned char Desc[18]={0},Expected[]={18,1,0,2,0,0,0,64};size_t N=sizeof(Desc);uint64_t D;void *M;assert(!Pad2DmaMap(&S,&O,1,1,Desc,&N,&D,&M));memcpy((void *)(uintptr_t)D,Expected,8);assert(Desc[7]==0);assert(!Pad2DmaUnmap(&S,&O,1,M)&&Desc[7]==64&&!memcmp(Desc,Expected,8));Cases++;
 assert(S.Allocations==1&&S.Reuses==16&&!S.Frees&&Allocations==1&&!Frees);
 discard_cache(&S);
 for(Mode=1;Mode<=3;++Mode){memset(&S,0,sizeof(S));unsigned char H[8]={0};N=8;D=0x112233;M=(void *)0x445566;unsigned A=Allocations,F=Frees;uint64_t R=Pad2DmaMap(&S,&O,1,1,H,&N,&D,&M);
  assert(R&&D==0x112233&&M==(void *)0x445566&&Frees==F);assert(S.Poisoned==(Mode!=1));
  if(S.Poisoned)assert(Pad2DmaMap(&S,&O,1,1,H,&N,&D,&M)==PAD2_DMA_DEVICE);
  if(Mode==3){free(LastAllocation);LastAllocation=NULL;}
  assert(Allocations==A+1);Cases++;
 }
 Mode=0;memset(&S,0,sizeof(S));unsigned char H[16]={0};void *Old,*New;N=16;assert(!Pad2DmaMap(&S,&O,1,1,H,&N,&D,&Old));assert(Pad2DmaUnmap(&S,&O,2,Old)==PAD2_DMA_INVALID);assert(!Pad2DmaUnmap(&S,&O,1,Old));assert(!Pad2DmaMap(&S,&O,1,1,H,&N,&D,&New)&&Old!=New);assert(Pad2DmaUnmap(&S,&O,1,Old)==PAD2_DMA_INVALID);assert(!Pad2DmaUnmap(&S,&O,1,New));Cases++;
 void *Mappings[64];for(unsigned I=0;I<64;++I){N=8;assert(!Pad2DmaMap(&S,&O,1,0,H,&N,&D,&Mappings[I]));}unsigned A=Allocations;assert(Pad2DmaMap(&S,&O,1,0,H,&N,&D,&M)==PAD2_DMA_NOMEM&&Allocations==A);for(unsigned I=0;I<64;++I)assert(!Pad2DmaUnmap(&S,&O,1,Mappings[I]));Cases++;
 for(unsigned Bad=0;Bad<7;++Bad){A=Allocations;N=Bad==0?0:Bad==1?SIZE_MAX:8;uint64_t R=Pad2DmaMap(&S,&O,Bad==2?0:1,Bad==3?2:0,Bad==4?NULL:Bad==5?(void *)(UINTPTR_MAX-3):H,&N,&D,Bad==6?NULL:&M);assert(R&&Allocations==A);Cases++;}
 S.Generation=UINTPTR_MAX/256;N=8;A=Allocations;assert(Pad2DmaMap(&S,&O,1,0,H,&N,&D,&M)==PAD2_DMA_NOMEM&&Allocations==A);Cases++;
 discard_cache(&S);
 memset(&S,0,sizeof(S));
 unsigned char Large[64*4096+1]={0};
 uint64_t Medium,Small,Big;
 N=16*4096+1;
 assert(!Pad2DmaMap(&S,&O,1,0,Large,&N,&Medium,&M)&&S.Slot[0].Pages==32);
 N=1;
 assert(!Pad2DmaMap(&S,&O,1,0,H,&N,&Small,&Old)&&S.Slot[1].Pages==16);
 assert(!Pad2DmaUnmap(&S,&O,1,M)&&!Pad2DmaUnmap(&S,&O,1,Old));
 N=32*4096+1;
 assert(!Pad2DmaMap(&S,&O,1,0,Large,&N,&Big,&M)&&S.Slot[2].Pages==64);
 assert(!Pad2DmaUnmap(&S,&O,1,M)&&S.Allocations==3&&!S.Frees);Cases++;

 N=8;memset(H,0xab,sizeof(H));A=Allocations;unsigned F=Frees;
 assert(!Pad2DmaMap(&S,&O,2,1,H+4,&N,&D,&New)&&D==Small&&New!=Old);
 assert(Pad2DmaUnmap(&S,&O,2,Old)==PAD2_DMA_INVALID);
 unsigned char *Bounce=(void *)(uintptr_t)D;
 assert(!memcmp(Bounce,H+4,N));memset(Bounce,0x37,16*4096);
 assert(!Pad2DmaUnmap(&S,&O,2,New));
 for(unsigned I=0;I<sizeof(H);++I)assert(H[I]==(I>=4&&I<12?0x37:0xab));
 assert(Allocations==A&&Frees==F&&S.Reuses==1);Cases++;

 for(unsigned I=0;I<PAD2_DMA_SLOTS;++I)assert(!Pad2DmaMap(&S,&O,2,0,H,&N,&D,&Mappings[I]));
 assert(S.Allocations==PAD2_DMA_SLOTS&&!S.Frees);
 for(unsigned I=0;I<3;++I)assert(!Pad2DmaUnmap(&S,&O,2,Mappings[I]));
 N=sizeof(Large);A=Allocations;F=Frees;
 assert(!Pad2DmaMap(&S,&O,2,0,Large,&N,&D,&M));
 assert(S.Slot[1].Pages==128&&S.Slot[1].Bounce==D);
 assert(S.Slot[0].Bounce==Medium&&S.Slot[2].Bounce==Big);
 assert(Allocations==A+1&&Frees==F+1&&S.Frees==1);Cases++;

 Mode=4;A=Allocations;
 assert(Pad2DmaMap(&S,&O,2,0,Large,&N,&D,&New)==PAD2_DMA_DEVICE);
 assert(S.Poisoned&&S.Slot[0].Used==PAD2_DMA_POISONED&&S.Frees==2);
 N=8;assert(Pad2DmaMap(&S,&O,2,0,H,&N,&D,&New)==PAD2_DMA_DEVICE);
 assert(Allocations==A&&Frees==F+2);
 assert(!Pad2DmaUnmap(&S,&O,2,M));
 for(unsigned I=3;I<PAD2_DMA_SLOTS;++I)assert(!Pad2DmaUnmap(&S,&O,2,Mappings[I]));
 discard_cache(&S);Cases++;
 printf("PASS: %u streaming DMA descriptor/copy/short-transfer/ownership/rollback/bounds cases\n",Cases);
}
