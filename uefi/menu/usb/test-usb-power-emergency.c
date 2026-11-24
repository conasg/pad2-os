/* Emergency boost-off after a poisoned charger session (REVIEW-4 finding 1).
 * Host model: a FIFO remote with lost, late and stale replies and a physical boost
 * that follows each transmitted on/off packet. No hardware access. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "Pad2UsbPowerProtocol.h"
enum {Answer,Delay,Drop,Silent,BadStatus,Delay2,SendFail,Dup2};
typedef struct {uint32_t w[6];unsigned bytes;} REPLY;
typedef struct {
 PAD2_UP_STATE S;
 unsigned Sends,Polls,Waits,NotReady,External;
 int Boost;               /* physical boost after the last transmitted on/off */
 uint32_t Decay[16];unsigned DecayN,DecayAt; /* VBUS samples after off, then 0.3 V */
 unsigned Script[64];      /* per send: Answer/Delay/Drop/Silent/BadStatus */
 REPLY Fifo[64];unsigned Head,Tail;
 REPLY Late[8];unsigned LateN;
 REPLY Late2[8];unsigned Late2N;
 REPLY Idle[8];unsigned IdleN,IdlePolls; /* delivered at the first poll with no transaction */
 const void *Seen[64];uint32_t Packets[64][6];
} T;
static T *cur;
static uint32_t vbus(T *t){
 if(t->External)return 5000000;
 if(t->Boost)return 5000000;
 return t->DecayAt<t->DecayN?t->Decay[t->DecayAt++]:300000;
}
static int ready(void *c){T *t=c;return !t->NotReady;}
static uint64_t send(void *c,const void *data,size_t n){
 T *t=c;const uint32_t *p=data;unsigned i=t->Sends++;assert(i<64&&n==24);
 for(unsigned k=0;k<i;++k)assert(t->Seen[k]!=data||data==t->S.Packet); /* spares are never reused */
 t->Seen[i]=data;memcpy(t->Packets[i],p,24);
 if(t->Script[i]==SendFail)return PAD2_UP_DEVICE; /* refused before transmission */
 for(unsigned k=0;k<t->LateN;++k)t->Fifo[t->Tail++]=t->Late[k]; /* late replies arrive first */
 t->LateN=0;
 for(unsigned k=0;k<t->Late2N;++k)t->Late[t->LateN++]=t->Late2[k]; /* one more send later */
 t->Late2N=0;
 unsigned boostop=p[2]==0x33&&p[4]==0x18||p[2]==0x300&&p[4]==0x13;
 if(boostop){t->Boost=p[5]!=0;t->DecayAt=0;}
 REPLY r={{0x800a,1,p[2],p[4],p[2]==0x32&&p[4]==1?vbus(t):p[5],0},24};
 switch(t->Script[i]){
 case Answer:t->Fifo[t->Tail++]=r;break;
 case BadStatus:r.w[5]=1;t->Fifo[t->Tail++]=r;break;
 case Delay:t->Late[t->LateN++]=r;break;
 case Delay2:t->Late2[t->Late2N++]=r;break;
 case Dup2:t->Fifo[t->Tail++]=r;t->Late2[t->Late2N++]=r;t->Late2[t->Late2N++]=r;break; /* answered, then two late copies */
 default:break;
 }
 return 0;
}
static uint64_t poll(void *c){
 T *t=c;t->Polls++;
 if(!t->S.Active){t->IdlePolls++;for(unsigned k=0;k<t->IdleN;++k)t->Fifo[t->Tail++]=t->Idle[k];t->IdleN=0;}
 if(t->Head<t->Tail){REPLY r=t->Fifo[t->Head++];(void)Pad2UpReceive(&t->S,r.w,r.bytes);}
 return 0;
}
static int txdone(void *c){(void)c;return 1;}
static void wait_tick(void *c){((T *)c)->Waits++;}
static PAD2_UP_IO io(T *t){return (PAD2_UP_IO){t,ready,send,poll,txdone,wait_tick};}
static uint64_t req(T *t,unsigned prop,unsigned set,uint32_t value,unsigned auth){
 PAD2_UP_IO i=io(t);uint32_t r=0xdead;t->S.WriteAuthorized=auth;
 uint64_t s=Pad2UpRequest(&t->S,&i,Pad2UpLegacy,prop,set,value,&r);t->S.WriteAuthorized=0;
 if(s)assert(r==0xdead);
 return s;
}
static unsigned cases;
/* Boost-on whose reply is lost: poisoned with boost physically on. */
static void powered_poisoned(T *t,unsigned how){
 memset(t,0,sizeof *t);cur=t;
 t->Script[0]=how;assert(req(t,Pad2UpBoost,1,1,1)==PAD2_UP_TIMEOUT);
 assert(t->S.Poisoned&&t->S.Failures==1&&t->Boost&&t->Sends==1);
}
int main(void){
 T t;
 /* 1. Lost boost-on reply: the off is transmitted and confirmed by two low reads. */
 powered_poisoned(&t,Drop);
 assert(req(&t,Pad2UpBoost,1,0,1)==0);assert(!t.Boost&&t.S.OffConfirmed);
 assert(t.Sends==4&&t.Packets[1][2]==0x33&&t.Packets[1][4]==0x18&&t.Packets[1][5]==0);
 assert(t.Packets[2][2]==0x32&&t.Packets[2][4]==1&&t.Packets[3][2]==0x32);
 assert(t.Waits>=PAD2_UP_OFF_GAP_TICKS);cases++;
 /* 2. Confirmed off is sticky: later offs send nothing; nothing else is admitted. */
 unsigned before=t.Sends;
 assert(req(&t,Pad2UpBoost,1,0,1)==0&&t.Sends==before);
 assert(req(&t,Pad2UpBoost,1,1,1)==PAD2_UP_DENIED);
 assert(req(&t,Pad2UpVoltage,0,0,0)==PAD2_UP_DENIED);
 assert(req(&t,Pad2UpTypeC,0,0,0)==PAD2_UP_DENIED);
 assert(req(&t,Pad2UpTypeC,1,0,1)==PAD2_UP_DENIED);
 assert(req(&t,Pad2UpCurrent,1,500,1)==PAD2_UP_DENIED);
 assert(t.Sends==before);cases++;
 /* 3. Boost-on reply arrives late, during the off: off ack is not trusted alone. */
 powered_poisoned(&t,Delay);
 assert(req(&t,Pad2UpBoost,1,0,1)==0&&!t.Boost&&t.Sends==4);cases++;
 /* 4. Unauthorized off while poisoned: refused, nothing sent. */
 powered_poisoned(&t,Drop);
 assert(req(&t,Pad2UpBoost,1,0,0)==PAD2_UP_DENIED&&t.Sends==1&&t.Boost);cases++;
 /* 5. Boost stays on (the off had no effect or a cable powers VBUS): unconfirmed. */
 powered_poisoned(&t,Drop);t.External=1;
 assert(req(&t,Pad2UpBoost,1,0,1)==PAD2_UP_DEVICE&&!t.S.OffConfirmed);
 assert(t.Sends==2+PAD2_UP_OFF_READS);cases++;
 /* 6. Slow decay: confirmation needs consecutive lows after it falls. */
 powered_poisoned(&t,Drop);
 t.Decay[0]=4100000;t.Decay[1]=2000000;t.Decay[2]=700000;t.Decay[3]=900000;t.DecayN=4;
 assert(req(&t,Pad2UpBoost,1,0,1)==0&&t.Sends==2+6);cases++;
 /* 7. A confirmation read is lost: unconfirmed, that read counts as a failure. */
 powered_poisoned(&t,Drop);t.Script[2]=Drop;
 assert(req(&t,Pad2UpBoost,1,0,1)==PAD2_UP_DEVICE&&t.S.Failures==2&&!t.S.OffConfirmed);
 /*    Next attempt resends the off and needs one more low read (three). */
 assert(req(&t,Pad2UpBoost,1,0,1)==0&&t.Sends==3+1+3);
 assert(t.Packets[3][2]==0x33&&t.Packets[3][5]==0);cases++;
 /* 8. Stale VBUS reply from a timed-out verify read (taken while boosted) shifts the
  *    chain by one; the high stale value resets the count, and the confirmation only
  *    completes on a reply to a post-off read. */
 memset(&t,0,sizeof t);
 assert(req(&t,Pad2UpBoost,1,1,1)==0&&t.Boost);
 t.Script[1]=Delay2;assert(req(&t,Pad2UpVoltage,0,0,0)==PAD2_UP_TIMEOUT);
 assert(t.S.Failures==1);
 assert(req(&t,Pad2UpBoost,1,0,1)==0&&!t.Boost);
 /* off + read(stale 5 V) + read(low) + read(low) */
 assert(t.Sends==2+1+3);cases++;
 /* 9. Same, but the stale value is low (taken before boost): it cannot confirm alone. */
 memset(&t,0,sizeof t);
 t.Script[0]=Delay2;assert(req(&t,Pad2UpVoltage,0,0,0)==PAD2_UP_TIMEOUT);
 /* poisoned before any boost: confirmation still demands a post-off reply */
 assert(req(&t,Pad2UpBoost,1,0,1)==0&&t.Sends==1+1+2);cases++;
 /* 10. A late reply for another property (Type-C GET, same opcode) lands inside the
  *     first VBUS read: rejected, unconfirmed; the retry then needs three lows. */
 memset(&t,0,sizeof t);
 t.Script[0]=Delay2;assert(req(&t,Pad2UpTypeC,0,0,0)==PAD2_UP_TIMEOUT);
 assert(req(&t,Pad2UpBoost,1,0,1)==PAD2_UP_DEVICE&&t.S.Failures==2&&t.Sends==3);
 assert(req(&t,Pad2UpBoost,1,0,1)==0&&t.Sends==3+1+3);cases++;
 /* 11. Remote error status on a read: unconfirmed. */
 powered_poisoned(&t,Drop);t.Script[2]=BadStatus;
 assert(req(&t,Pad2UpBoost,1,0,1)==PAD2_UP_DEVICE&&!t.S.OffConfirmed);cases++;
 /* 12. Closed channel: nothing may be sent. */
 powered_poisoned(&t,Drop);t.S.Closed=1;
 assert(req(&t,Pad2UpBoost,1,0,1)==PAD2_UP_DENIED&&t.Sends==1);cases++;
 /* 13. Transport down: not ready, nothing sent. */
 powered_poisoned(&t,Drop);t.NotReady=1;
 assert(req(&t,Pad2UpBoost,1,0,1)==PAD2_UP_NOT_READY&&t.Sends==1);cases++;
 /* 14. Unpoisoned off whose reply is lost: resent from a spare, then confirmed. */
 memset(&t,0,sizeof t);
 assert(req(&t,Pad2UpBoost,1,1,1)==0&&t.Boost);
 t.Script[1]=Drop;
 assert(req(&t,Pad2UpBoost,1,0,1)==0&&t.S.OffConfirmed);
 assert(t.Sends==2+1+2&&t.Packets[2][2]==0x33&&t.Packets[2][5]==0);
 assert(t.Seen[1]==t.S.Packet&&t.Seen[2]!=t.S.Packet);cases++;
 /* 15. Ordinary success leaves no emergency state. */
 memset(&t,0,sizeof t);
 assert(req(&t,Pad2UpBoost,1,1,1)==0&&req(&t,Pad2UpBoost,1,0,1)==0);
 assert(t.Sends==2&&!t.S.Poisoned&&!t.S.OffAttempts&&!t.S.Failures);cases++;
 /* 16. Spares run out: repeated unconfirmed attempts end in a refusal, not reuse. */
 powered_poisoned(&t,Drop);t.External=1;
 unsigned attempts=0;
 while(req(&t,Pad2UpBoost,1,0,1)!=PAD2_UP_DENIED){assert(++attempts<10);}
 assert(t.S.SpareUsed==PAD2_UP_SPARES&&attempts==4);cases++;
 /* 17. Vendor variant uses its own boost id. */
 memset(&t,0,sizeof t);
 {PAD2_UP_IO i=io(&t);uint32_t r=0;t.S.WriteAuthorized=1;t.Script[0]=Drop;
  assert(Pad2UpRequest(&t.S,&i,Pad2UpVendor,Pad2UpBoost,1,1,&r)==PAD2_UP_TIMEOUT);
  assert(Pad2UpRequest(&t.S,&i,Pad2UpVendor,Pad2UpBoost,1,0,&r)==0);
  assert(t.Packets[1][2]==0x300&&t.Packets[1][4]==0x13&&t.Packets[2][2]==0x32&&t.Packets[2][4]==1);}
 cases++;
 /* 18. Active transaction: refused. */
 powered_poisoned(&t,Drop);t.S.Active=1;
 assert(req(&t,Pad2UpBoost,1,0,1)==PAD2_UP_DENIED&&t.Sends==1);cases++;
 /* 19. REVIEW-5 #1: a malformed notice latched NotificationFault while powered. The
  *     cut must still be transmitted, and is confirmed. */
 powered_poisoned(&t,Drop);t.S.Observe=1;t.S.NotificationFault=1;
 assert(req(&t,Pad2UpBoost,1,0,1)==0&&!t.Boost&&t.Sends==4&&!t.S.Observe);cases++;
 /* 20. REVIEW-5 #2: the off is refused by the transport. Nothing confirms it, even
  *     with low replies available; no reads are sent. */
 powered_poisoned(&t,Drop);t.Script[1]=SendFail;
 assert(req(&t,Pad2UpBoost,1,0,1)==PAD2_UP_DEVICE&&t.Boost&&t.Sends==2&&!t.S.OffConfirmed);cases++;
 /* 21. Two copies of an old low VBUS reply arrive between transactions while VBUS is
  *     really high. The idle polls before the first read flush them to the native
  *     owner, so the reads see 5 V and nothing confirms. Without the drain both copies
  *     would satisfy the two reads this attempt needs. */
 powered_poisoned(&t,Drop);t.External=1;
 t.Idle[0]=t.Idle[1]=(REPLY){{0x800a,1,0x32,1,300000,0},24};t.IdleN=2;
 assert(req(&t,Pad2UpBoost,1,0,1)==PAD2_UP_DEVICE&&!t.S.OffConfirmed&&t.IdlePolls>=PAD2_UP_OFF_GAP_TICKS);
 assert(t.S.LastOffMicrovolts==5000000);cases++;
 printf("PASS: %u emergency-off cases; no hardware access\n",cases);
 return 0;
}
