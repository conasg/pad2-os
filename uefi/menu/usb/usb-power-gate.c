/* Private exports appended to the pinned r8 PMIC channel image. Public shutdown
 * entry remains unchanged. Only call from menu TPL_APPLICATION, after the exact
 * source/board checks and qualified firmware/channel startup. */
#include "Pad2UsbPowerProtocol.h"
#include "../shutdown/Pad2ShutdownSubmit.h"
extern volatile unsigned char link_up[],channel_up[],tx_done[];
extern uintptr_t transport[],channel[],boot_services[];
extern uint64_t previous_rx(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);
extern uint64_t native_rx_done(void *,unsigned);
static PAD2_UP_STATE usb_state;
static uint64_t last_rx_bytes,last_rx_disposition;
static uint32_t last_rx_words[6];
static unsigned usb_closing;
static uint64_t last_status;static int last_result;static unsigned last_phase,last_polls;
/* Diagnostic record of non-reply frames (type != 1: notifications, subscribe acks).
 * Read-only for the menu; it changes no handling. Entry: disposition<<56 | bytes<<48 |
 * (opcode&0xffff)<<32 | word 3 (0 if absent). */
#define USB_EVENTS 32
static uint32_t event_seq;static uint64_t events[USB_EVENTS];
static void record(uint64_t bytes,uint64_t data){
 if(data&&bytes<12){events[event_seq++%USB_EVENTS]=(last_rx_disposition<<56)|(bytes<<48);return;} /* never read */
 if(data){
  const unsigned char *p=(const unsigned char *)(uintptr_t)data;
  if(Pad2UpRead32(p)==0x800a&&Pad2UpRead32(p+4)!=1)
   events[event_seq++%USB_EVENTS]=(last_rx_disposition<<56)|((bytes>255?255:bytes)<<48)|
    ((uint64_t)(Pad2UpRead32(p+8)&0xffff)<<32)|(bytes>=16?Pad2UpRead32(p+12):0);
 }
}
static int ready(void *ctx){
 (void)ctx;
 if(*link_up!=1||*channel_up!=1||!*transport||!*channel||!*boot_services)return 0;
 uintptr_t *p=(uintptr_t *)*transport;return p[5]&&p[16];
}
static PAD2_SUBMIT_RESULT property_submission;
/* The appended image has no base relocations: code addresses must be formed
 * PC-relative at run time, never stored as constant tables the loader cannot fix. */
static inline void *pc_relative(void *p){__asm__ volatile("" : "+r"(p));return p;}
static uint64_t poll(void *ctx);
static void wait_tick(void *ctx);
static int no_completion(void *ctx){
 (void)ctx;return !*tx_done&&!usb_state.Reply&&!usb_state.Rejected&&!usb_state.NotificationFault;
}
/* Same pinned r8 LPASS route as the qualified notification adapter. Only its
 * -5/no-intent path precedes payload submission; other failures never retry. */
static int unsubmitted_path(void *ctx){
 (void)ctx;uintptr_t table=*transport;if(table<0xd0c8||!*channel)return 0;
 uintptr_t base=table-0xd0c8,*p=(uintptr_t *)table,*ch=(uintptr_t *)*channel;
 if((base&0xfff)||p[0]!=0x10001||p[5]!=base+0x1644||p[16]!=base+0xf5d8||!ch[13])return 0;
 uintptr_t *xport=(uintptr_t *)ch[13];
 if(xport[12]!=base+0x5884||!xport[20])return 0;
 return ((uintptr_t *)xport[20])[17]==base+0x3974;
}
static uint64_t raw_send(void *ctx,const void *data,size_t n,int *result){
 (void)ctx;uintptr_t *p=(uintptr_t *)*transport;
 uint64_t status=((uint64_t (*)(uintptr_t,uintptr_t,const void *,size_t,unsigned,int *))p[5])
  (*channel,usb_state.Opcode,data,n,0,result);
 last_status=status;last_result=*result;last_phase=1;
 return status;
}
static uint64_t send(void *ctx,const void *data,size_t n){
 /* Clear once, before first submission; never erase completion while waiting. */
 *tx_done=0;
 PAD2_SUBMIT_IO io={ctx,pc_relative(ready),pc_relative(no_completion),pc_relative(unsubmitted_path),
  pc_relative(raw_send),pc_relative(poll),pc_relative(wait_tick)};
 return Pad2ChannelSubmit(&io,data,n,usb_state.Opcode==4?28:24,&property_submission);
}
static uint64_t poll(void *ctx){
 (void)ctx;int result=-1;uintptr_t *p=(uintptr_t *)*transport;
 uint64_t status=((uint64_t (*)(uintptr_t,int *))p[16])(*channel,&result);
 last_status=status;last_result=result;last_phase=2;last_polls++;
 return status?status:result?PAD2_UP_DEVICE:0;
}
static int sent(void *ctx){(void)ctx;return *tx_done==1;}
static void wait_tick(void *ctx){(void)ctx;uintptr_t *p=(uintptr_t *)*boot_services;((void (*)(uintptr_t))p[31])(10000);}
/* No automatic retries, source-mode detection, PMIC register access or disk IO.
 * Caller supplies authorization only after independent exact-board checks.
 * Result is untouched on failure; variant is pinned by that board's DT. */
uint64_t usb_power_request(unsigned variant,unsigned property,unsigned set,uint32_t value,uint32_t *result,unsigned authorized){
 if(!ready(0))return PAD2_UP_NOT_READY;
 uintptr_t *bs=(uintptr_t *)*boot_services;
 if(!bs[3]||!bs[4]||!bs[31])return PAD2_UP_NOT_READY;
 uintptr_t old=((uintptr_t (*)(uintptr_t))bs[3])(31);
 if(old!=4&&!(old==8&&property==Pad2UpBoost&&set==1&&value==0&&authorized==1)){((void (*)(uintptr_t))bs[4])(old);return PAD2_UP_DENIED;}
 ((void (*)(uintptr_t))bs[4])(16);
 /* Timer-based native clients cannot interleave a second TX while we poll the
  * transport explicitly. Refuse calls already at a higher interrupt priority. */
 uint64_t status;
 {
  property_submission=(PAD2_SUBMIT_RESULT){0};last_polls=0;last_phase=0;last_status=0;last_result=0;
  last_rx_bytes=last_rx_disposition=0;
  for(unsigned i=0;i<6;++i)last_rx_words[i]=0;
  usb_state.WriteAuthorized=authorized==1;
  PAD2_UP_IO io={0,pc_relative(ready),pc_relative(send),pc_relative(poll),pc_relative(sent),pc_relative(wait_tick)};
  status=Pad2UpRequest(&usb_state,&io,variant,property,set,value,result);
  usb_state.WriteAuthorized=0;
 }
 ((void (*)(uintptr_t))bs[4])(old);
 return status;
}
uint64_t usb_power_rx(uint64_t a,uint64_t b,uint64_t c,uint64_t data,uint64_t bytes,uint64_t f){
 last_rx_bytes=bytes;last_rx_disposition=0;
 for(unsigned i=0;i<6;++i)last_rx_words[i]=data&&bytes>=4u*(i+1)?Pad2UpRead32((const unsigned char *)(uintptr_t)data+4*i):0;
 /* Poisoned covers the emergency drain, where neither Active nor Observe is set: a short
  * frame must never reach the native parser, which reads the opcode before the length. */
 if((usb_state.Active||usb_state.Observe||usb_state.Poisoned||usb_closing)&&(!data||bytes<12)) {
  usb_state.NotificationFault=1;
  usb_state.Rejected=1;last_rx_disposition=3;
  record(bytes,data); /* before the release: the frame is the remote's again after it */
  return data?native_rx_done((void *)(uintptr_t)data,1):PAD2_UP_DEVICE;
 }
 if(Pad2UpReceive(&usb_state,(const void *)(uintptr_t)data,(size_t)bytes)) {
  last_rx_disposition=1;record(bytes,data);
  uint64_t s=native_rx_done((void *)(uintptr_t)data,1);
  if(s){usb_state.Rejected=1;last_rx_disposition=4;}
  return s;
 }
 last_rx_disposition=2;record(bytes,data);return previous_rx(a,b,c,data,bytes,f);
}

/* Poll-only entry also works at callback TPL for a bounded source-status timer.
 * It never starts a second transport transaction or enables power. */
uint64_t usb_power_source(unsigned *known,unsigned *requested){
 if(!known||!requested)return PAD2_UP_INVALID;
 if(!usb_state.Observe||usb_state.Active||usb_state.Poisoned||!ready(0))return PAD2_UP_NOT_READY;
 uintptr_t *bs=(uintptr_t *)*boot_services;
 if(!bs[3]||!bs[4])return PAD2_UP_NOT_READY;
 uintptr_t old=((uintptr_t (*)(uintptr_t))bs[3])(31);
 if(old!=4&&old!=8){((void (*)(uintptr_t))bs[4])(old);return PAD2_UP_DENIED;}
 ((void (*)(uintptr_t))bs[4])(16);
 uint64_t status=poll(0);
 if(!status&&(!ready(0)||usb_state.NotificationFault))status=PAD2_UP_DEVICE;
 if(status)usb_state.Poisoned=1;
 else{*known=usb_state.SourceKnown;*requested=usb_state.SourceRequested;}
 ((void (*)(uintptr_t))bs[4])(old);return status;
}
/* Close while ADSP is still running: require the peer's channel-state callback
 * before the caller stops firmware. Never poll a channel after its close ACK. */
uint64_t usb_power_close(void){
 if(usb_state.Active||usb_state.Poisoned||!ready(0))return PAD2_UP_NOT_READY;
 uintptr_t *bs=(uintptr_t *)*boot_services,*p=(uintptr_t *)*transport;
 if(!p[4]||!bs[3]||!bs[4]||!bs[31])return PAD2_UP_NOT_READY;
 uintptr_t old=((uintptr_t (*)(uintptr_t))bs[3])(31);
 if(old!=4){((void (*)(uintptr_t))bs[4])(old);return PAD2_UP_DENIED;}
 ((void (*)(uintptr_t))bs[4])(16);usb_state.Observe=0;usb_closing=1;
 usb_state.Closed=1; /* no emergency send may follow a close attempt */
 int result=-1;uint64_t status=((uint64_t (*)(uintptr_t,int *))p[4])(*channel,&result);
 last_status=status;last_result=result;last_phase=3;
 if(!status&&result)status=PAD2_UP_DEVICE;
 if(!status){
  status=PAD2_UP_TIMEOUT;
  for(unsigned i=0;i<100;++i){
   if(!*channel_up){status=0;break;}
   uint64_t polled=poll(0);if(polled){status=polled;break;}
   if(!*channel_up){status=0;break;}
   wait_tick(0);
  }
 }
 usb_state.Poisoned=1; /* Successful close is terminal for this private session. */
 if(!status){*channel=0;*tx_done=0;}
 usb_closing=0;
 ((void (*)(uintptr_t))bs[4])(old);return status;
}

/* Twenty-word failure-only report. Bounded protocol header words only; never
 * expose caller pointers, full packets or shared FIFO contents. */
uint64_t usb_power_diagnostics(uint64_t *out){
 if(!out)return PAD2_UP_INVALID;
 out[0]=UINT64_C(0x5041443255503033);out[1]=usb_state.Opcode;out[2]=usb_state.Property;
 out[3]=usb_state.RemoteStatus;out[4]=usb_state.Value;
 out[5]=(usb_state.Active?1u:0u)|(usb_state.Poisoned?2u:0u)|(usb_state.NotificationFault?4u:0u)|
  (usb_state.OffAttempts?8u:0u)|(usb_state.OffConfirmed?16u:0u)|(usb_state.Closed?32u:0u)|
  ((uint64_t)(usb_state.Failures&0xff)<<8)|((uint64_t)(usb_state.SpareUsed&0xff)<<16)|((uint64_t)usb_state.LastOffMicrovolts<<32);
 out[6]=usb_state.SourceKnown;out[7]=usb_state.SourceRequested;
 out[8]=last_status;out[9]=(uint64_t)(int64_t)last_result;out[10]=last_phase;out[11]=last_polls;
 out[12]=last_rx_bytes;for(unsigned i=0;i<6;++i)out[13+i]=last_rx_words[i];
 out[19]=last_rx_disposition;return 0;
}

/* Private additive ABI; existing twenty-word report remains unchanged. */
uint64_t usb_power_submit_diagnostics(uint64_t *out){
 if(!out)return PAD2_UP_INVALID;
 out[0]=UINT64_C(0x5041443255505331);out[1]=property_submission.Attempts;
 out[2]=property_submission.NoIntent;out[3]=property_submission.Polls;
 out[4]=property_submission.Accepted;out[5]=property_submission.Status;
 out[6]=(uint64_t)(int64_t)property_submission.FirstNative;
 out[7]=(uint64_t)(int64_t)property_submission.LastNative;return 0;
}

/* Private additive ABI (r6): out[0] magic, out[1] records ever made, out[2..33] the ring
 * (slot seq%32). Pure memory read: safe at any TPL, never touches the transport. */
uint64_t usb_power_events(uint64_t *out){
 if(!out)return PAD2_UP_INVALID;
 out[0]=UINT64_C(0x5041443255504556);out[1]=event_seq;
 for(unsigned i=0;i<USB_EVENTS;++i)out[2+i]=events[i];
 return 0;
}
