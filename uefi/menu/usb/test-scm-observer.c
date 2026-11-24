#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define PAD2_SCM_OBSERVER_HOST_TEST 1
#include "scm-stop-observer.c"
int main(void){unsigned cases=0;uint32_t *fb=malloc(3000*2120*4+128);assert(fb);
 for(unsigned mode=0;mode<14;++mode){memset(&state,0,sizeof(state));uintptr_t ptr=(uintptr_t)fb+64;uint64_t bytes=3000*2120*4;unsigned stride=3000,height=2120,x=64,y=192;
  if(mode==1)ptr=0;if(mode==2)ptr++;if(mode==3)stride=1295;if(mode==4)stride=4097;if(mode==5)height=767;if(mode==6)height=4097;if(mode==7)x=3000-1296+1;if(mode==8)y=2120-768+1;if(mode==9)bytes--;if(mode==10)bytes=0x4000001;if(mode==11)ptr=UINTPTR_MAX-3;
  uint64_t s=scm_stop_observer_arm(ptr,bytes,stride,height,x,y);assert((s==0)==(mode==0||mode==12||mode==13));cases++;
  if(s)continue;assert(scm_stop_observer_arm(ptr,bytes,stride,height,x,y)==ERR(15));
  uint64_t args[8]={0x42000206,1,1},out[8]={1};if(mode==12){args[2]=2;scm_stop_observer_before(args);scm_stop_observer_after(out);assert(!state.D.Started&&state.D.Foreign==1);continue;}
  scm_stop_observer_before(args);assert(state.D.Entered==1&&state.D.Returned==0&&state.D.Phase==1);scm_stop_observer_after(out);assert(state.D.Returned==1&&state.D.Last==1&&state.D.Phase==2);
  for(unsigned i=0;i<30;++i){args[0]=1;scm_stop_observer_before(args);scm_stop_observer_after(out);}out[0]=0;scm_stop_observer_before(args);scm_stop_observer_after(out);assert(state.D.Entered==32&&state.D.Returned==32&&!state.D.Last);
  assert(scm_stop_observer_snapshot(NULL)==ERR(2));struct snapshot d;assert(!scm_stop_observer_snapshot(&d)&&!memcmp(&d,&state.D,sizeof(d)));assert(!scm_stop_observer_disarm()&&scm_stop_observer_disarm()==ERR(6));d=state.D;scm_stop_observer_before(args);scm_stop_observer_after(out);assert(!memcmp(&d,&state.D,sizeof(d)));cases+=7;
 }
 memset(&state,0,sizeof(state));memset(fb,0xa5,3000*2120*4+128);assert(!scm_stop_observer_arm((uintptr_t)fb+64,3000*2120*4,3000,2120,64,192));
 for(unsigned y=0;y<2120;++y)for(unsigned x=0;x<3000;++x)if(y<192||y>=960||x<64||x>=1360)assert(fb[16+y*3000+x]==0);
 for(unsigned i=0;i<16;++i)assert(fb[i]==0xa5a5a5a5&&fb[16+3000*2120+i]==0xa5a5a5a5);free(fb);printf("PASS: %u observer bounds/lifecycle plus qualified framebuffer clear/paint containment cases\n",cases+1);
}
