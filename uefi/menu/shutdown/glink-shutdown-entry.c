/* Offline candidate: start only the LPASS SMEM transport for an explicit
 * terminal shutdown attempt. Never dispatch this on the normal OS boot path.
 * Symbols and structures apply only to the SHA-pinned retained GLinkDxe. */
#include <stdint.h>
#include <stddef.h>
extern uintptr_t gl_bs[], gl_config[], gl_contexts[];
uint64_t gl_report[32]={UINT64_C(0x50414432474c3033)};
extern uintptr_t gl_smem_protocol[];
/* Replace only the native receive-lookup call site, not the shared protocol.
 * Call once with the same parameter block; preserve its status and outputs. */
uint64_t gl_observe_receive_lookup(uint32_t *p) {
 uintptr_t *protocol=(uintptr_t *)*gl_smem_protocol;
 gl_report[22]++;
 gl_report[26]=p[0];gl_report[27]=p[1];gl_report[28]=p[6];
 uint64_t s=((uint64_t (*)(void *))protocol[4])(p);
 gl_report[23]=s;gl_report[24]=p[2];
 gl_report[25]=*(uintptr_t *)(p+4)!=0;gl_report[29]=p[6];
 return s;
}
extern uint64_t native_fifo_poll(void *);
/* Observe only fields owned by the pinned native context. Shared index loads
 * are volatile; the snapshot is not atomic and never writes peer-owned data. */
static void gl_snapshot(uintptr_t *ctx, unsigned at) {
 if(!ctx || !ctx[20] || !ctx[29] || !ctx[30])return;
 gl_report[at]=*(volatile uint32_t *)(ctx[20]+28);
 gl_report[at+1]=*(uint32_t *)((unsigned char *)ctx+268);
 volatile uint32_t *tx=(volatile uint32_t *)ctx[29];
 volatile uint32_t *rx=(volatile uint32_t *)ctx[30];
 gl_report[at+2]=tx[0];gl_report[at+3]=tx[1];
 gl_report[at+4]=rx[0];gl_report[at+5]=rx[1];
}
uint64_t gl_observe_fifo_poll(void *ctx) {
 uint64_t s=native_fifo_poll(ctx);
 gl_report[8]++;gl_report[9]=(uint64_t)(int64_t)(int32_t)s;
 gl_snapshot(ctx,16);
 return s;
}
extern uint32_t gl_config_count[];
extern unsigned char gl_protocol[], gl_protocol_guid[];
extern void gl_core_init(void);
extern uint64_t gl_smem_init(void), gl_native_config(void);
#define ERR(n) (UINT64_C(0x8000000000000000)|(n))
static const unsigned char deps[][16]={
 {0x76,0xb7,0x89,0x03,0x5f,0x62,0xeb,0x11,0x83,0xbe,0xc7,0x41,0xa9,0x13,0xde,0x34},
 {0xd0,0xc7,0xe5,0xf4,0x39,0xd2,0xcb,0x47,0xaa,0xcd,0x7f,0x66,0xef,0x76,0x32,0x38},
 {0x7c,0xde,0x61,0x9e,0x27,0x99,0x28,0x4f,0x9f,0x3d,0x32,0x07,0x05,0xd8,0x18,0x01},
 {0xd7,0x8a,0x85,0x52,0x16,0x8b,0x37,0x41,0x9c,0x64,0xdf,0xe0,0x4d,0x94,0x2e,0x80}
};
/* Filter parsed native descriptors before native SMEM setup can reset FIFOs.
 * LPASS alone is needed by PMIC_RTR_ADSP_APPS. QMP/AOP is never initialized. */
uint64_t gl_lpass_config(void) {
 uint64_t status=gl_native_config();
 if(status)return status;
 unsigned n=*gl_config_count,found=0,index=0;
 unsigned char *p=(unsigned char *)*gl_config;
 if(!p || !n || n>14)return 1;
 for(unsigned i=0;i<n;i++) {
  const char *name=*(const char **)(p+i*56);
  if(name && name[0]=='l' && name[1]=='p' && name[2]=='a' &&
     name[3]=='s' && name[4]=='s' && !name[5]) {found++;index=i;}
 }
 if(found!=1)return 1;
 const uint32_t *v=(const uint32_t *)(p+index*56+8);
 // Exact LPASS edge from retained xbl_config: host2, 16KiB FIFO, 4KiB MTU,
 // IPC destination3/signal0, no custom allocator or interrupt-clear callback.
 if(v[0]!=2 || v[1]!=0x4000 || v[2]!=0x1000 || v[3]!=3 || v[4]!=0 ||
    *(uintptr_t *)(p+index*56+40) || *(uintptr_t *)(p+index*56+48))return 1;
 if(index)for(unsigned i=0;i<56;i++)p[i]=p[index*56+i];
 *gl_config_count=1;
 return 0;
}
uint64_t gl_shutdown_entry(void) {
 uintptr_t *bs=(uintptr_t *)*gl_bs;
 if(!bs || !bs[40] || !bs[41])return ERR(6);
 for(unsigned i=0;i<sizeof(deps)/sizeof(deps[0]);i++) {
  uintptr_t protocol=0;
  uint64_t s=((uint64_t (*)(const void *,void *,uintptr_t *))bs[40])(deps[i],0,&protocol);
  if(s)return s;
  if(!protocol)return ERR(6);
 }
 gl_report[1]=1;
 gl_core_init();
 gl_report[1]=2;
 if(gl_smem_init())return ERR(7);
 // Native SMEM init may return success after silently dropping a failed edge.
 // Require a registered LPASS context and allocated local FIFO before publishing.
 uintptr_t *ctx=(uintptr_t *)*gl_contexts;
 if(!ctx || *gl_config_count!=1 || !ctx[26] || !ctx[21] ||
    !ctx[20] || !ctx[28] || !ctx[29] || !ctx[30] || !ctx[31] ||
    *(uint32_t *)((unsigned char *)ctx+264)!=0x4000)return ERR(6);
 if(ctx[17]!=(uintptr_t)native_fifo_poll)return ERR(6);
 gl_snapshot(ctx,10);
 gl_snapshot(ctx,16);
 ctx[17]=(uintptr_t)gl_observe_fifo_poll;
 gl_report[2]=1;
 gl_report[1]=4;
 uintptr_t handle=0;
 return ((uint64_t (*)(uintptr_t *,void *,void *,uintptr_t))bs[41])(&handle,gl_protocol_guid,gl_protocol,0);
}

/* Read by the owning menu through this loaded image only, never persistent.
 * Wrappers preserve native ABI and status; these are observations, not retries. */
extern uint64_t native_register(void *,void *,int *);
extern uint64_t native_link_poll(void *,int *,int *);
extern uint64_t native_open(void *,void **,int *);
extern uint64_t native_channel_poll(void *,int *);
uint64_t gl_observe_register(void *a,void *b,int *result) {
 gl_report[1]=5;uint64_t s=native_register(a,b,result);
 gl_report[3]=s;gl_report[4]=(uint64_t)(int64_t)*result;return s;
}
uint64_t gl_observe_link_poll(void *a,int *state,int *result) {
 gl_report[1]=6;gl_report[5]++;uint64_t s=native_link_poll(a,state,result);
 gl_report[3]=s;gl_report[4]=(uint64_t)(int64_t)*result;gl_report[7]=(uint64_t)(int64_t)*state;return s;
}
uint64_t gl_observe_open(void *a,void **b,int *result) {
 gl_report[1]=7;uint64_t s=native_open(a,b,result);
 gl_report[3]=s;gl_report[4]=(uint64_t)(int64_t)*result;return s;
}
uint64_t gl_observe_channel_poll(void *a,int *result) {
 gl_report[1]=8;gl_report[6]++;uint64_t s=native_channel_poll(a,result);
 gl_report[3]=s;gl_report[4]=(uint64_t)(int64_t)*result;return s;
}
