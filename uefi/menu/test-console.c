#include <stdint.h>
#include <stdlib.h>
#include <assert.h>
#define STATIC static
#define VOID void
#define UINTN size_t
#define UINT32 uint32_t
#include "Pad2ConsoleScale.h"
int main(void) {
 for(size_t chars=1;chars<=125;chars+=31){
  size_t w=chars*8,h=19,n=w*h;
  uint32_t *s=malloc(n*4),*guard=malloc((n*9+2)*4),*d=guard+1;
  guard[0]=guard[n*9+1]=0x12345678;
  for(size_t i=0;i<n;i++)s[i]=(uint32_t)(i*1234567);
  Pad2ConsoleScale(s,d,w,h);
  assert(guard[0]==0x12345678&&guard[n*9+1]==0x12345678);
  for(size_t y=0;y<h*3;y++)for(size_t x=0;x<w*3;x++)assert(d[y*w*3+x]==s[(y/3)*w+x/3]);
  free(s);free(guard);
 }
 return 0;
}
