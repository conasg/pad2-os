/* Private lifecycle observer for one hash-pinned PILProxyDxe. Public event1/2/8/16
 * callbacks are unchanged. Only owned ADSP timer/SSR callbacks are suppressed
 * once checked shutdown begins; all other contexts retain original behavior. */
#include <stdint.h>
#include <stddef.h>
extern uintptr_t proxy_bs[];
extern unsigned char proxy_configs[];
extern void native_timer(uintptr_t,void *);
extern uint64_t original_timer(uintptr_t,void *);
extern uint64_t original_ssr(unsigned,void *);
#define E(n) ((UINT64_C(1)<<63)|(n))
static struct {uintptr_t Context,Timer;unsigned Armed,Stopping,Fault;} owner;
static int adsp_context(void *context){
 uintptr_t at=(uintptr_t)context,start=(uintptr_t)proxy_configs;
 return at>=start&&at<start+960&&(at-start)%96==0&&*(uint32_t *)at==1;
}
uint64_t usb_proxy_arm(void){
 if(owner.Armed)return E(15);
 /* No attachment to a pre-existing ADSP vote configuration/timer. */
 for(unsigned i=0;i<10;++i)if(*(uint32_t *)(proxy_configs+i*96)==1)return E(20);
 owner.Armed=1;return 0;
}
uint64_t usb_proxy_create_event(uint32_t type,uintptr_t tpl,void (*notify)(uintptr_t,void *),void *context,uintptr_t *event){
 uintptr_t *bs=(uintptr_t *)*proxy_bs;
 uint64_t s=((uint64_t (*)(uint32_t,uintptr_t,void (*)(uintptr_t,void *),void *,uintptr_t *))bs[10])(type,tpl,notify,context,event);
 if(owner.Armed&&adsp_context(context)&&notify==native_timer){
  if(s||!event||!*event||type!=0x80000200u||tpl!=8||owner.Stopping||owner.Timer)owner.Fault=1;
  else{owner.Context=(uintptr_t)context;owner.Timer=*event;}
 }
 return s;
}
uint64_t usb_proxy_set_timer(uintptr_t event,unsigned type,uint64_t trigger){
 uintptr_t *bs=(uintptr_t *)*proxy_bs;
 uint64_t s=((uint64_t (*)(uintptr_t,unsigned,uint64_t))bs[11])(event,type,trigger);
 if(owner.Armed&&owner.Timer==event&&(s||type!=2))owner.Fault=1;
 return s;
}
uint64_t usb_proxy_timer(uintptr_t event,void *context){
 if(owner.Armed&&adsp_context(context)){
  if(owner.Stopping)return 0;
  if(owner.Timer==event){owner.Timer=0;owner.Context=(uintptr_t)context;}
 }
 uint64_t s=original_timer(event,context);
 if(s&&owner.Armed&&adsp_context(context))owner.Fault=1;return s;
}
uint64_t usb_proxy_ssr(unsigned event,void *context){
 if(owner.Armed&&owner.Stopping&&adsp_context(context))return 0;
 uint64_t s=original_ssr(event,context);
 if(s&&owner.Armed&&adsp_context(context))owner.Fault=1;return s;
}
uint64_t usb_proxy_stop_begin(void){
 if(!owner.Armed||owner.Stopping||owner.Fault)return E(15);
 uintptr_t context=0;unsigned matches=0;
 for(unsigned i=0;i<10;++i)if(*(uint32_t *)(proxy_configs+i*96)==1){context=(uintptr_t)proxy_configs+i*96;matches++;}
 if(matches!=1||(owner.Context&&owner.Context!=context))return E(33);
 owner.Stopping=1;owner.Context=context;
 if(owner.Timer){
  uintptr_t *bs=(uintptr_t *)*proxy_bs;
  if(!bs||!bs[11]||!bs[14]){owner.Fault=1;return E(6);}
  uint64_t s=((uint64_t (*)(uintptr_t,unsigned,uint64_t))bs[11])(owner.Timer,0,0);
  if(s){owner.Fault=1;return s;}
  s=((uint64_t (*)(uintptr_t))bs[14])(owner.Timer);if(s){owner.Fault=1;return s;}
  owner.Timer=0;
 }
 return 0;
}
uint64_t usb_proxy_status(void){return owner.Armed&&!owner.Fault?0:E(6);}
