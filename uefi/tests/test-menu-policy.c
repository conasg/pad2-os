#include <assert.h>
#include "Pad2MenuPolicy.h"
int main(void) {
 unsigned a=1; assert(Pad2CountdownTick(&a,0,0,19200000)==5);
 assert(Pad2CountdownTick(&a,0,19200000*4ULL+1,19200000)==1);
 assert(Pad2CountdownTick(&a,0,19200000*5ULL,19200000)==0);
 for(unsigned k=1;k<8;k++) {a=1;assert(Pad2CountdownTick(&a,k,19200000*5ULL,19200000)==-1);assert(!a);}
 a=1;assert(Pad2CountdownTick(&a,0,0,0)==-1);
 PAD2_MENU_STATE s={1,0,0,8,0};
 for(int i=0;i<8;i++)assert(Pad2MenuTick(&s,1,1)==-1);
 for(int i=0;i<3;i++)assert(Pad2MenuTick(&s,0,1)==-1);
 assert(s.Armed);
 for(int i=0;i<3;i++)assert(Pad2MenuTick(&s,2,1)==-1);
 assert(s.Selected==0);
 for(int i=0;i<3;i++)assert(Pad2MenuTick(&s,0,1)==-1);
 assert(Pad2MenuTick(&s,1,1)==-1);assert(Pad2MenuTick(&s,1,1)==-1);assert(Pad2MenuTick(&s,1,1)==0);
 assert(Pad2MenuTick(&s,1,1)==-1);
 for(unsigned n=1;n<=PAD2_MENU_MAX_ENTRIES;++n) {
   PAD2_MENU_STATE m={0,0,0,8,0};
   for(unsigned cycle=0;cycle<n+1;++cycle) {
     for(int i=0;i<3;++i)Pad2MenuTickCount(&m,0,1,n);
     for(int i=0;i<3;++i)Pad2MenuTickCount(&m,4,1,n);
     assert(m.Selected==(cycle+1<n?cycle+1:n-1)); /* stops at the last */
   }
   for(int i=0;i<3;++i)Pad2MenuTickCount(&m,0,1,n);
   for(int i=0;i<2;++i)assert(Pad2MenuTickCount(&m,1,1,n)==-1);
   assert(Pad2MenuTickCount(&m,1,1,n)==(int)n-1);
   for(unsigned cycle=0;cycle<n+1;++cycle) {
     for(int i=0;i<3;++i)Pad2MenuTickCount(&m,0,1,n);
     for(int i=0;i<3;++i)Pad2MenuTickCount(&m,2,1,n);
     assert(m.Selected==(n-1>cycle+1?n-2-cycle:0)); /* stops at the first */
   }
   for(int i=0;i<3;++i)Pad2MenuTickCount(&m,0,1,n);
   assert(Pad2MenuTickCount(&m,1,1,n)==-1);
   assert(Pad2MenuTickCount(&m,1,1,n)==-1);
   assert(Pad2MenuTickCount(&m,1,1,n)==(int)m.Selected);
 }
 {PAD2_MENU_STATE d={0,0,0,8,0};
  for(int i=0;i<3;++i)Pad2MenuTickCount(&d,0,1,3);
  for(int i=0;i<3;++i)Pad2MenuTickCount(&d,4,1,3); assert(d.Selected==1); /* down: next */
  for(int i=0;i<3;++i)Pad2MenuTickCount(&d,0,1,3);
  for(int i=0;i<3;++i)Pad2MenuTickCount(&d,2,1,3); assert(d.Selected==0); /* up: previous */
  for(int i=0;i<3;++i)Pad2MenuTickCount(&d,0,1,3);
  for(int i=0;i<3;++i)Pad2MenuTickCount(&d,2,1,3); assert(d.Selected==0); /* no wrap */ }
 a=1;assert(Pad2CountdownTickSeconds(&a,0,0,19200000,0)==0);
 a=1;assert(Pad2CountdownTickSeconds(&a,0,0,19200000,60)==60);
 assert(Pad2CountdownTickSeconds(&a,0,19200000ULL*60,19200000,60)==0);
 a=1;assert(Pad2CountdownTickSeconds(&a,0,0,19200000,61)==-1);
 assert(Pad2MenuTickCount(&s,0,1,0)==-2);
 assert(PAD2_MENU_MAX_ENTRIES==43);
 assert(Pad2MenuTickCount(&s,0,1,PAD2_MENU_MAX_ENTRIES+1)==-2);
 return 0;
}
