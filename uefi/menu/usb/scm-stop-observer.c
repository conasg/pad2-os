/* RAM-only observer. No services, allocation, SMCs, clocks or power writes.
 * The assembly bridge preserves all incoming and outgoing SMC registers.
 * Only a caller-qualified splash rectangle is painted, at sparse samples. */
#include <stdint.h>
#include <stddef.h>
#define ERR(n) ((UINT64_C(1)<<63)|(n))
struct snapshot {uint64_t Magic,Armed,Started,Entered,Returned,Last,FirstId,FirstInfo,FirstArg,Phase,Foreign,BaseState,FirstState,NowState,CallX6,CallX7,BackX6,BackX7,NextX6,NextX7,BaselineKnown;};
static struct {struct snapshot D;uintptr_t Fb;uint64_t Bytes;uint32_t Stride,Height,X,Y;} state;
static const char letters[]="0123456789ABCDEFNTRULSX M:IOWK";
static const uint8_t glyph[][5]={{62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{33,65,69,75,49},{24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},{54,73,73,73,54},{6,73,73,41,30},{126,17,17,17,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,65,62},{127,73,73,73,65},{127,9,9,9,1},{127,2,4,8,127},{1,1,127,1,1},{127,9,25,41,70},{63,64,64,64,63},{127,64,64,64,64},{70,73,73,73,49},{99,20,8,20,99},{0,0,0,0,0},{127,2,12,2,127},{0,54,54,0,0},{0,65,127,65,0},{62,65,65,65,62},{63,64,56,64,63},{127,8,20,34,65}};
/* Passive GICv3 reads. Never acknowledge an interrupt or change its mask.
 * SRE is read in the same EL-specific way as the retained GIC driver; the
 * pending/mask registers are touched only when that interface is enabled. */
__attribute__((noinline)) uint64_t scm_stop_observer_context(void){
#if defined(__aarch64__) && !defined(PAD2_SCM_OBSERVER_HOST_TEST)
 uint64_t daif,el,sre=0,pmr=0,pending=1023,enabled=0;
 __asm__ volatile("mrs %0, daif":"=r"(daif));__asm__ volatile("mrs %0, CurrentEL":"=r"(el));
 if(el==4)__asm__ volatile("mrs %0, ICC_SRE_EL1":"=r"(sre));
 else if(el==8)__asm__ volatile("mrs %0, ICC_SRE_EL2":"=r"(sre));
 if((el==4||el==8)&&(sre&1)){
  __asm__ volatile("mrs %0, ICC_PMR_EL1":"=r"(pmr));
  __asm__ volatile("mrs %0, ICC_HPPIR1_EL1":"=r"(pending));
  __asm__ volatile("mrs %0, ICC_IGRPEN1_EL1":"=r"(enabled));
 }
 return (daif&0x3c0)|((el&15)<<12)|((sre&1)<<16)|((pmr&255)<<24)|((pending&1023)<<32)|((enabled&1)<<48);
#else
 return UINT64_C(0x000103ff80014040);
#endif
}
static void paint(void){
 /* Fixed readable diagnostic rows: 27 cells *48 pixels, 64 pixels per row; twelve rows total. */
 uint64_t values[12]={state.D.Entered,state.D.Returned,state.D.Last,state.D.BaseState,state.D.FirstState,state.D.NowState,state.D.CallX6,state.D.CallX7,state.D.BackX6,state.D.BackX7,state.D.NextX6,state.D.NextX7};
 const char labels[12][12]={"SMC ENTER: ","SMC RETURN:","LAST X0:   ","BASE STATE:","FIRST STATE","NOW STATE: ","CALL X6:   ","CALL X7:   ","BACK X6:   ","BACK X7:   ","NEXT X6:   ","NEXT X7:   "};
 for(unsigned row=0;row<12;++row)for(unsigned y=0;y<64;++y){
  volatile uint32_t *line=(volatile uint32_t *)(state.Fb+((uint64_t)(state.Y+row*64+y)*state.Stride+state.X)*4);
  for(unsigned cell=0;cell<27;++cell){unsigned c;if(cell<11){for(c=0;c<sizeof(letters)-1&&letters[c]!=labels[row][cell];++c){}}else c=(unsigned)(values[row]>>((26-cell)*4))&15;
   for(unsigned x=0;x<48;++x)line[cell*48+x]=(c<sizeof(glyph)/sizeof(glyph[0])&&x<40&&y<56&&(glyph[c][x/8]&(1u<<(y/8))))?0xffffff:0;
  }
#if defined(__aarch64__) && !defined(PAD2_SCM_OBSERVER_HOST_TEST)
  uintptr_t ctr;__asm__ volatile("mrs %0, ctr_el0":"=r"(ctr));uintptr_t step=(uintptr_t)4<<((ctr>>16)&15);
  for(uintptr_t at=(uintptr_t)line&~(step-1);at<(uintptr_t)(line+1296);at+=step)__asm__ volatile("dc cvac, %0"::"r"(at):"memory");
#endif
 }
#if defined(__aarch64__) && !defined(PAD2_SCM_OBSERVER_HOST_TEST)
 __asm__ volatile("dsb sy":::"memory");
#endif
}
static void clear_frame(void){
 for(unsigned y=0;y<state.Height;++y){volatile uint32_t *row=(volatile uint32_t *)(state.Fb+(uint64_t)y*state.Stride*4);
  for(unsigned x=0;x<state.Stride;++x)row[x]=0;
#if defined(__aarch64__) && !defined(PAD2_SCM_OBSERVER_HOST_TEST)
  uintptr_t ctr;__asm__ volatile("mrs %0, ctr_el0":"=r"(ctr));uintptr_t step=(uintptr_t)4<<((ctr>>16)&15);
  for(uintptr_t at=(uintptr_t)row&~(step-1);at<(uintptr_t)(row+state.Stride);at+=step)__asm__ volatile("dc cvac, %0"::"r"(at):"memory");
#endif
 }
#if defined(__aarch64__) && !defined(PAD2_SCM_OBSERVER_HOST_TEST)
 __asm__ volatile("dsb sy":::"memory");
#endif
}
uint64_t scm_stop_observer_arm(uintptr_t fb,uint64_t bytes,uint32_t stride,uint32_t height,uint32_t x,uint32_t y){
 if(state.D.Armed||state.D.Started)return ERR(15);
 if(!fb||(fb&3)||stride<1296||stride>4096||height<768||height>4096||x>stride-1296||y>height-768||bytes<(uint64_t)stride*height*4||bytes>UINT64_C(0x4000000)||fb>UINTPTR_MAX-bytes)return ERR(2);
 state.Fb=fb;state.Bytes=bytes;state.Stride=stride;state.Height=height;state.X=x;state.Y=y;
 state.D.Magic=UINT64_C(0x5041443253434d32);state.D.Armed=1;clear_frame();paint();return 0;
}
void scm_stop_observer_before(const uint64_t *r){
 if(!state.D.Armed){if(r[0]==UINT64_C(0x42000205)&&r[1]==1&&r[2]==1){state.D.BaseState=scm_stop_observer_context();state.D.BaselineKnown=1;}return;}
 if(!state.D.Started){if(r[0]!=UINT64_C(0x42000206)||r[1]!=1||r[2]!=1){state.D.Foreign++;return;}
  state.D.Started=1;state.D.FirstId=r[0];state.D.FirstInfo=r[1];state.D.FirstArg=r[2];state.D.FirstState=scm_stop_observer_context();state.D.CallX6=r[6];state.D.CallX7=r[7];}
 if(state.D.Entered!=UINT64_MAX)state.D.Entered++;state.D.Phase=1;
 uint64_t n=state.D.Entered;if(n<=4||!(n&(n-1))){state.D.NowState=scm_stop_observer_context();if(n==2){state.D.NextX6=r[6];state.D.NextX7=r[7];}paint();}
}
void scm_stop_observer_after(const uint64_t *r){
 if(!state.D.Armed||!state.D.Started)return;
 if(!state.D.Returned){state.D.BackX6=r[6];state.D.BackX7=r[7];}
 if(state.D.Returned!=UINT64_MAX)state.D.Returned++;state.D.Last=r[0];state.D.Phase=2;
 uint64_t n=state.D.Returned;if((int32_t)r[0]<=0||n<=4||!(n&(n-1)))paint();
}
uint64_t scm_stop_observer_snapshot(struct snapshot *d){if(!d)return ERR(2);for(unsigned i=0;i<sizeof(*d)/8;++i)((volatile uint64_t *)d)[i]=((const volatile uint64_t *)&state.D)[i];return 0;}
uint64_t scm_stop_observer_disarm(void){if(!state.D.Armed)return ERR(6);state.D.Armed=0;return 0;}
