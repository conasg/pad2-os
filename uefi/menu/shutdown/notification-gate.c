/* Pinned PmicGlinkDxe adapter. All symbols are RVAs bound by the offline linker.
 * This changes notification and ownership of its RX response in the test image.
 * Unrelated and inactive receive callbacks retain the original implementation. */
#include "Pad2ShutdownDelivery.h"
#include "Pad2ShutdownSubmit.h"
extern volatile unsigned char link_up[], channel_up[], tx_done[];
extern uintptr_t transport[], channel[], boot_services[];
extern uint64_t original_rx(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);
extern uint64_t native_rx_done(void *,unsigned);
static PAD2_SD_STATE state;
static uint64_t send_status,poll_status,release_status,final_status;
static uint64_t rx_count,rx_bytes,rx_owner,rx_type,rx_opcode,rx_disposition;
static int send_result,poll_result;
static unsigned phase,polls;
static PAD2_SUBMIT_RESULT submission;
static int ready(void *ctx){
 (void)ctx;if(*link_up!=1||*channel_up!=1||!*transport||!*channel||!*boot_services)return 0;
 uintptr_t *p=(uintptr_t *)*transport,*bs=(uintptr_t *)*boot_services;return p[5]&&p[16]&&bs[31];
}
static uint64_t poll(void *ctx);
static void wait_tick(void *ctx);
static int no_completion(void *ctx){(void)ctx;return !*tx_done&&!state.Ack&&!state.Rejected&&!state.ReceiveStatus;}
/* -5 is not a universal retransmission permit. Verify the exact native SMEM
 * path whose intent failure precedes all payload transmission. The original
 * Channel poll must be the pinned r8 observation wrapper (RVA 0xf5d8),
 * not the original unwrapped entry. The loaded
 * GLink PE identity is qualified by the owning firmware startup beforehand. */
static int unsubmitted_path(void *ctx){
 (void)ctx;uintptr_t table=*transport;if(table<0xd0c8||!*channel)return 0;
 uintptr_t base=table-0xd0c8,*p=(uintptr_t *)table,*ch=(uintptr_t *)*channel;
 if((base&0xfff)||p[0]!=0x10001||p[5]!=base+0x1644||p[16]!=base+0xf5d8||!ch[13])return 0;
 uintptr_t *xport=(uintptr_t *)ch[13];
 if(xport[12]!=base+0x5884||!xport[20])return 0;
 return ((uintptr_t *)xport[20])[17]==base+0x3974;
}
static uint64_t raw_send(void *ctx,const void *data,size_t n,int *result){
 (void)ctx;
 uintptr_t *p=(uintptr_t *)*transport;
 uint64_t status=((uint64_t (*)(uintptr_t,uintptr_t,const void *,size_t,unsigned,int *))p[5])(*channel,0x47,data,n,0,result);
 send_status=status;send_result=*result;phase=2;return status;
}
static uint64_t send(void *ctx,const void *data,size_t n){
 *tx_done=0; /* Previous operation completed before this owned terminal action. */
 PAD2_SUBMIT_IO io={ctx,ready,no_completion,unsubmitted_path,raw_send,poll,wait_tick};
 return Pad2ShutdownSubmit(&io,data,n,&submission);
}
static uint64_t poll(void *ctx){
 (void)ctx;int result=-1;uintptr_t *p=(uintptr_t *)*transport;
 uint64_t status=((uint64_t (*)(uintptr_t,int *))p[16])(*channel,&result);
 poll_status=status;poll_result=result;phase=3;polls++;
 return status?status:result?PAD2_SD_DEVICE_ERROR:0;
}
static int sent(void *ctx){(void)ctx;return *tx_done==1;}
static void wait_tick(void *ctx){(void)ctx;uintptr_t *p=(uintptr_t *)*boot_services;((void (*)(uintptr_t))p[31])(10000);}
uint64_t shutdown_notify(void){
 send_status=poll_status=release_status=final_status=0;
 rx_count=rx_bytes=rx_owner=rx_type=rx_opcode=rx_disposition=0;
 send_result=poll_result=0;phase=1;polls=0;
 submission=(PAD2_SUBMIT_RESULT){0};
 PAD2_SD_IO io={0,ready,send,poll,sent,wait_tick};
 final_status=Pad2SdDeliver(&state,&io);phase=6;
 return final_status;
}
uint64_t observe_rx(uint64_t a,uint64_t b,uint64_t c,uint64_t data,uint64_t bytes,uint64_t f){
 if(state.Active){
  const unsigned char *p=(const void *)(uintptr_t)data;
  rx_count++;rx_bytes=bytes;rx_disposition=3;
  rx_owner=p&&bytes>=4?Pad2Sd32(p):0;
  rx_type=p&&bytes>=8?Pad2Sd32(p+4):0;
  rx_opcode=p&&bytes>=12?Pad2Sd32(p+8):0;phase=4;
 }
 if(state.Active && (!data || bytes<12 || Pad2SdMatches((const void *)(uintptr_t)data,(size_t)bytes))){
  /* The pinned original parser has no opcode 0x47 case. Own only this
   * response (and malformed short input), and return its buffer exactly once.
   * A callback return value is not propagated by every transport poll, so
   * latch release failure before delivery is allowed to succeed. */
  Pad2SdReceive(&state,(const void *)(uintptr_t)data,(size_t)bytes);
  uint64_t status=data?native_rx_done((void *)(uintptr_t)data,1):PAD2_SD_DEVICE_ERROR;
  release_status=status;rx_disposition=!data||bytes<12?2:1;phase=5;
  if(status || bytes<12 || !data)state.ReceiveStatus=status?status:PAD2_SD_DEVICE_ERROR;
  return status;
 }
 return original_rx(a,b,c,data,bytes,f);
}

/* Private, twenty-word failure report. No pointers, arbitrary payload bytes or
 * shared-memory contents. Caller binds its RVA and image identity at build. */
uint64_t shutdown_diagnostics(uint64_t *out){
 if(!out)return PAD2_SD_ERROR|2;
 out[0]=UINT64_C(0x5041443253443031);out[1]=phase;
 out[2]=send_status;out[3]=(uint64_t)(int64_t)send_result;
 out[4]=poll_status;out[5]=(uint64_t)(int64_t)poll_result;out[6]=polls;
 out[7]=rx_count;out[8]=rx_bytes;out[9]=rx_owner;out[10]=rx_type;out[11]=rx_opcode;
 out[12]=rx_disposition;out[13]=release_status;out[14]=state.Ack;out[15]=state.Rejected;
 out[16]=state.ReceiveStatus;out[17]=final_status;out[18]=*tx_done;
 out[19]=(*link_up==1?1u:0u)|(*channel_up==1?2u:0u)|(*transport?4u:0u)|(*channel?8u:0u);
 return 0;
}

/* Separate bounded report preserves the existing twenty-word RX ABI. */
uint64_t shutdown_submit_diagnostics(uint64_t *out){
 if(!out)return PAD2_SD_ERROR|2;
 out[0]=UINT64_C(0x5041443253533031);out[1]=submission.Attempts;
 out[2]=submission.NoIntent;out[3]=submission.Polls;out[4]=submission.Accepted;
 out[5]=submission.Status;out[6]=(uint64_t)(int64_t)submission.FirstNative;
 out[7]=(uint64_t)(int64_t)submission.LastNative;return 0;
}
