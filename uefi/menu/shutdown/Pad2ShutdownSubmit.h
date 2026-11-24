#ifndef PAD2_SHUTDOWN_SUBMIT_H
#define PAD2_SHUTDOWN_SUBMIT_H
#include <stdint.h>
#include <stddef.h>
/* Only for the SHA-pinned LPASS/SMEM GLink sender with flags=0. Its protocol
 * wrapper maps a native -5 to EFI_COMPROMISED_DATA. In that exact path no
 * matching remote RX intent was removed and no payload transmission started.
 * This is a pre-submission wait, never a retry after acceptance/ambiguity.
 * The native flags requesting a blocking intent wait are deliberately unused.
 */
#define PAD2_SUBMIT_ERROR (UINT64_C(1)<<63)
#define PAD2_SUBMIT_DATA (PAD2_SUBMIT_ERROR|33)
#define PAD2_SUBMIT_DEVICE (PAD2_SUBMIT_ERROR|7)
#define PAD2_SUBMIT_NOT_READY (PAD2_SUBMIT_ERROR|6)
#define PAD2_SUBMIT_TIMEOUT (PAD2_SUBMIT_ERROR|18)
typedef struct {
 void *Context;
 int (*Ready)(void *);
 int (*NoCompletion)(void *);
 int (*VerifyUnsubmittedPath)(void *);
 uint64_t (*Send)(void *,const void *,size_t,int *);
 uint64_t (*Poll)(void *);
 void (*Wait)(void *);
} PAD2_SUBMIT_IO;
typedef struct {
 unsigned Attempts,NoIntent,Polls,Accepted;
 int FirstNative,LastNative;
 uint64_t Status;
} PAD2_SUBMIT_RESULT;
static uint64_t Pad2ChannelSubmit(const PAD2_SUBMIT_IO *io,
 const void *data,size_t bytes,size_t expected,PAD2_SUBMIT_RESULT *r){
 if(!r)return PAD2_SUBMIT_DEVICE;
 *r=(PAD2_SUBMIT_RESULT){0};
 if(!io||!io->Ready||!io->NoCompletion||!io->VerifyUnsubmittedPath||!io->Send||!io->Poll||!io->Wait||!data||(expected!=12&&expected!=24&&expected!=28)||bytes!=expected)
  return r->Status=PAD2_SUBMIT_DEVICE;
 for(unsigned attempt=0;attempt<100;++attempt){
  if(!io->Ready(io->Context))return r->Status=PAD2_SUBMIT_NOT_READY;
  if(!io->NoCompletion(io->Context))return r->Status=PAD2_SUBMIT_DATA;
  int native=-1;r->Attempts++;
  uint64_t status=io->Send(io->Context,data,bytes,&native);
  if(r->Attempts==1)r->FirstNative=native;r->LastNative=native;
  if(!status&&!native){r->Accepted=1;return r->Status=0;}
  if(status!=PAD2_SUBMIT_DATA||native!=-5)
   return r->Status=status?status:PAD2_SUBMIT_DEVICE;
  if(io->VerifyUnsubmittedPath(io->Context)!=1)return r->Status=PAD2_SUBMIT_DATA;
  ++r->NoIntent;
  if(!io->NoCompletion(io->Context))return r->Status=PAD2_SUBMIT_DATA;
  if(attempt==99)return r->Status=PAD2_SUBMIT_TIMEOUT;
  ++r->Polls;status=io->Poll(io->Context);
  if(status)return r->Status=status;
  if(!io->Ready(io->Context))return r->Status=PAD2_SUBMIT_NOT_READY;
  if(!io->NoCompletion(io->Context))return r->Status=PAD2_SUBMIT_DATA;
  io->Wait(io->Context);
 }
 return r->Status=PAD2_SUBMIT_TIMEOUT;
}
/* Preserve the notification caller's exact 12-byte contract. */
static inline uint64_t Pad2ShutdownSubmit(const PAD2_SUBMIT_IO *io,
 const void *data,size_t bytes,PAD2_SUBMIT_RESULT *r){
 return Pad2ChannelSubmit(io,data,bytes,12,r);
}
#endif
