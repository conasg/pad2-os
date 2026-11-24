#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "Pad2UsbPlug.h"

typedef struct {PAD2_USB_PLUG Policy; uint64_t Now;} RUN;
typedef PAD2_PLUG_ACTION A;
#define T ((PAD2_PLUG_EVENT){.Kind=Pad2PlugTick})
#define BEGIN ((PAD2_PLUG_EVENT){.Kind=Pad2PlugBegin})
#define END ((PAD2_PLUG_EVENT){.Kind=Pad2PlugEnd})
#define SOURCE(k,r) ((PAD2_PLUG_EVENT){.Kind=Pad2PlugSourceUpdate,.Known=(k),.Requested=(r)})
#define VOLT(v) ((PAD2_PLUG_EVENT){.Kind=Pad2PlugVbusRead,.Ok=1,.Microvolts=(v)})
#define BOOST ((PAD2_PLUG_EVENT){.Kind=Pad2PlugBoostDone,.Ok=1})
#define LIMIT ((PAD2_PLUG_EVENT){.Kind=Pad2PlugLimitDone,.Ok=1})
#define SCAN(n) ((PAD2_PLUG_EVENT){.Kind=Pad2PlugScanDone,.Ok=1,.Disks=(n)})

enum {Off,Searching,FirstScan,Watching,Checking,Limiting,Starting,VerifyRead,
 VerifyIdle,Settling,SettleRead,DriveScan,Online,OnlineRead,Stopping,
 RemovalScan,Failed,SafetyStop,Ended,States};
static RUN state[States];
static unsigned cases;

static void expect(RUN *r,unsigned ms,PAD2_PLUG_EVENT e,A want){
 r->Now+=ms;
 A got=Pad2UsbPlugStep(&r->Policy,e,r->Now);
 if(got!=want)fprintf(stderr,"time %llu event %d phase %d action %d expected %d\n",
                      (unsigned long long)r->Now,e.Kind,r->Policy.Phase,got,want);
 assert(got==want);
}
static void ui(RUN *r,int busy,unsigned disks,const char *status){
 assert(Pad2UsbPlugBusy(&r->Policy)==busy);
 assert(Pad2UsbPlugDisks(&r->Policy)==disks);
 assert(!strcmp(Pad2UsbPlugStatus(&r->Policy),status));
}
static void happy(void){
 RUN r={0};
 expect(&r,0,BEGIN,Pad2PlugNone);state[Searching]=r;
 ui(&r,1,0,"Scanning");
 expect(&r,1499,T,Pad2PlugNone);
 expect(&r,1,T,Pad2PlugRescan);state[FirstScan]=r;
 expect(&r,0,SCAN(0),Pad2PlugNone);state[Watching]=r;
 ui(&r,0,0,"Watching");
 expect(&r,1,SOURCE(1,1),Pad2PlugReadVbus);state[Checking]=r;
 ui(&r,1,0,"Powering");
 expect(&r,0,VOLT(800000),Pad2PlugSetLimit500mA);state[Limiting]=r;
 expect(&r,0,LIMIT,Pad2PlugBoostOn);state[Starting]=r;
 expect(&r,0,BOOST,Pad2PlugReadVbus);state[VerifyRead]=r;
 expect(&r,0,VOLT(4399999),Pad2PlugNone);state[VerifyIdle]=r;
 expect(&r,100,T,Pad2PlugReadVbus);
 expect(&r,0,VOLT(4400000),Pad2PlugNone);state[Settling]=r;
 expect(&r,1499,T,Pad2PlugReadVbus);state[SettleRead]=r;
 expect(&r,0,VOLT(5500000),Pad2PlugNone);
 expect(&r,1,T,Pad2PlugRescan);state[DriveScan]=r;
 expect(&r,0,SCAN(1),Pad2PlugNone);state[Online]=r;
 ui(&r,0,1,"Ready");
 expect(&r,100,T,Pad2PlugReadVbus);state[OnlineRead]=r;
 expect(&r,0,SOURCE(1,0),Pad2PlugBoostOff);state[Stopping]=r;
 expect(&r,1,BOOST,Pad2PlugRescan);state[RemovalScan]=r;
 expect(&r,0,SCAN(0),Pad2PlugNone);
 ui(&r,0,0,"Watching");
 expect(&r,0,END,Pad2PlugNone);state[Ended]=r;
 r=state[Checking];expect(&r,0,LIMIT,Pad2PlugFault);state[Failed]=r;
 r=state[Online];expect(&r,0,LIMIT,Pad2PlugBoostOff);state[SafetyStop]=r;
 cases++;
}

/* Independent action oracle. Columns correspond to all eight event kinds;
 * the source column uses a known withdrawal. Lowercase x and y also require
 * a latched Fault (x issues a safety stop, y keeps the outstanding stop). */
static void matrix(void){
 static const char rows[States][9]={
  [Off]="--ffff--",       [Searching]="--ffff--",   [FirstScan]="--fff---",
  [Watching]="--ffff--",  [Checking]="--lfff--",    [Limiting]="--ffbf--",
  [Starting]="-sxrxx-s", [VerifyRead]="-s-xxx-s",  [VerifyIdle]="rsxxxx-s",
  [Settling]="rsxxxx-s",  [SettleRead]="-s-xxx-s",  [DriveScan]="-sxxx--s",
  [Online]="rsxxxx-s",    [OnlineRead]="-s-xxx-s",  [Stopping]="--ycyy--",
  [RemovalScan]="--fff---",[Failed]="--------",     [SafetyStop]="--------",
  [Ended]="--------"
 };
 PAD2_PLUG_EVENT events[]={T,SOURCE(1,0),VOLT(0),BOOST,LIMIT,SCAN(0),BEGIN,END};
 for(unsigned i=0;i<States;i++)for(unsigned k=0;k<8;k++){
  RUN r=state[i];
  char c=rows[i][k];
  A a=Pad2PlugNone;
  switch(c){
  case '-':case 'y':break;
  case 'r':a=Pad2PlugReadVbus;break;
  case 'l':a=Pad2PlugSetLimit500mA;break;
  case 'b':a=Pad2PlugBoostOn;break;
  case 's':case 'x':a=Pad2PlugBoostOff;break;
  case 'c':a=Pad2PlugRescan;break;
  case 'f':a=Pad2PlugFault;break;
  default:assert(0);
  }
  expect(&r,0,events[k],a);
  if(c=='x'||c=='y'||c=='f'){
   assert(r.Policy.Phase==Pad2PlugFailed);
   expect(&r,100,T,Pad2PlugNone);
  }
  if(k==7){
   assert(r.Policy.Phase==Pad2PlugOff);
   for(unsigned j=0;j<8;j++)expect(&r,100,events[j],Pad2PlugNone);
  }
  cases++;
 }
}
static void boundaries(void){
 RUN r=state[Checking];
 expect(&r,0,VOLT(5000000),Pad2PlugNone);ui(&r,0,0,"Watching");
 expect(&r,100,T,Pad2PlugNone);
 expect(&r,0,SOURCE(1,1),Pad2PlugReadVbus);
 expect(&r,0,VOLT(800001),Pad2PlugNone);cases++;

 for(unsigned i=Checking;i<=Limiting;i++)for(unsigned known=0;known<=1;known++)
 for(unsigned regrant=0;regrant<=1;regrant++){
  r=state[i];expect(&r,0,SOURCE(known,!known),Pad2PlugNone);
  if(regrant)expect(&r,0,SOURCE(1,1),Pad2PlugNone);
  expect(&r,0,i==Checking?VOLT(0):LIMIT,regrant?Pad2PlugReadVbus:Pad2PlugNone);
  assert(r.Policy.Phase==(regrant?Pad2PlugChecking:Pad2PlugWatching));cases++;
 }
 r=state[FirstScan];expect(&r,0,SOURCE(1,1),Pad2PlugNone);
 expect(&r,0,SCAN(0),Pad2PlugReadVbus);cases++;
 r=state[RemovalScan];
 expect(&r,10,SOURCE(1,1),Pad2PlugNone);expect(&r,0,SCAN(0),Pad2PlugNone);
 expect(&r,200,SOURCE(1,0),Pad2PlugNone);expect(&r,289,SOURCE(1,1),Pad2PlugNone);
 expect(&r,1,T,Pad2PlugNone);ui(&r,0,0,"Watching");
 expect(&r,0,SOURCE(1,1),Pad2PlugReadVbus);cases++;
 r=state[RemovalScan];expect(&r,500,SOURCE(1,1),Pad2PlugNone);
 expect(&r,1,SCAN(0),Pad2PlugReadVbus);cases++;

 r=state[Watching];
 for(unsigned n=0;n<5;n++){
  expect(&r,500,SOURCE(1,1),Pad2PlugReadVbus);
  expect(&r,0,VOLT(0),Pad2PlugSetLimit500mA);expect(&r,0,LIMIT,Pad2PlugBoostOn);
  expect(&r,0,BOOST,Pad2PlugReadVbus);expect(&r,0,SOURCE(1,0),Pad2PlugBoostOff);
  expect(&r,0,BOOST,Pad2PlugRescan);expect(&r,0,SCAN(0),Pad2PlugNone);
 }
 expect(&r,500,SOURCE(1,1),Pad2PlugFault);cases++;

 for(unsigned i=0;i<3;i++){
  r=state[VerifyRead];expect(&r,999,T,Pad2PlugNone);
  if(i==0)expect(&r,1,VOLT(5500000),Pad2PlugNone);
  if(i==1)expect(&r,1,T,Pad2PlugBoostOff);
  if(i==2)expect(&r,2,VOLT(4400000),Pad2PlugBoostOff);
  cases++;
 }
 r=state[OnlineRead];
 for(unsigned i=0;i<6;i++){
  expect(&r,0,VOLT(i==2?4400000:4399999),i==5?Pad2PlugBoostOff:Pad2PlugNone);
  if(i<5)expect(&r,100,T,Pad2PlugReadVbus);
 }
 ui(&r,0,1,"Fault");cases++;
}
static void failures(void){
 static const unsigned ids[]={FirstScan,Checking,Limiting,Starting,VerifyRead,SettleRead,
                              DriveScan,OnlineRead,Stopping,RemovalScan};
 static const PAD2_PLUG_KIND kinds[]={Pad2PlugScanDone,Pad2PlugVbusRead,Pad2PlugLimitDone,
  Pad2PlugBoostDone,Pad2PlugVbusRead,Pad2PlugVbusRead,Pad2PlugScanDone,Pad2PlugVbusRead,
  Pad2PlugBoostDone,Pad2PlugScanDone};
 for(unsigned i=0;i<sizeof(ids)/sizeof(*ids);i++){
  RUN r=state[ids[i]];
  int stop=ids[i]>=Starting && ids[i]<=OnlineRead;
  expect(&r,0,(PAD2_PLUG_EVENT){.Kind=kinds[i]},stop?Pad2PlugBoostOff:Pad2PlugFault);
  assert(r.Policy.Phase==Pad2PlugFailed);
  expect(&r,100,T,Pad2PlugNone);
  if(stop)expect(&r,0,BOOST,Pad2PlugNone);
  expect(&r,0,SOURCE(1,1),Pad2PlugNone);
  expect(&r,0,END,ids[i]==Stopping?Pad2PlugBoostOff:Pad2PlugNone);cases++;
 }
 RUN r=state[SafetyStop];
 expect(&r,0,(PAD2_PLUG_EVENT){.Kind=Pad2PlugBoostDone},Pad2PlugNone);
 expect(&r,100,T,Pad2PlugNone);expect(&r,0,END,Pad2PlugBoostOff);cases++;
 const unsigned reads[]={VerifyRead,SettleRead,OnlineRead};
 for(unsigned i=0;i<3;i++){
  r=state[reads[i]];expect(&r,0,VOLT(5500001),Pad2PlugBoostOff);
  expect(&r,0,BOOST,Pad2PlugNone);ui(&r,0,r.Policy.Disks,"Fault");cases++;
 }
}

static uint32_t seed=0x5bd18a73;
static uint32_t random32(void){
 seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
 return seed;
}
/* Observe only adapter-visible inputs and outputs. Each successful limit
 * needs its own qualifying read issued under an uninterrupted grant. */
static void random_sequences(void){
 RUN r={0};
 A pending=Pad2PlugNone;
 unsigned granted=0,checking=0,limited=0,starts=0,observed=0;
 uint64_t allowAt=0;
 int restart=1;
 for(unsigned i=0;i<250000;i++){
  uint32_t choice=random32()%100;
  PAD2_PLUG_EVENT e=T;
  r.Now+=random32()%301;
  if(restart){
   r=(RUN){0};pending=Pad2PlugNone;allowAt=0;
   granted=checking=limited=starts=0;restart=0;e=BEGIN;
  }else if(choice<2)e=END;
  else if(choice<5)e=(PAD2_PLUG_EVENT){.Kind=(PAD2_PLUG_KIND)(random32()%8)};
  else if(choice<28)e=SOURCE(random32()%8!=0,random32()%4!=0);
  else if(choice<82){
   switch(pending){
   case Pad2PlugReadVbus:{
    static const uint32_t uv[]={0,800000,800001,4399999,4400000,5500000,5500001};
    e=VOLT(uv[random32()%7]);break;
   }
   case Pad2PlugSetLimit500mA:e=LIMIT;break;
   case Pad2PlugBoostOn:case Pad2PlugBoostOff:e=BOOST;break;
   case Pad2PlugRescan:e=SCAN(random32()%4);break;
   default:break;
   }
   if(random32()%30==0)e.Ok=0;
  }
  if(e.Kind==Pad2PlugSourceUpdate){
   granted=e.Known && e.Requested && r.Now>=allowAt && pending!=Pad2PlugBoostOff;
   if(!granted)checking=limited=0;
  }
  if(pending==Pad2PlugBoostOff && e.Kind==Pad2PlugBoostDone && e.Ok){
   allowAt=r.Now+500;granted=checking=limited=0;
  }
  A a=Pad2UsbPlugStep(&r.Policy,e,r.Now);
  if(a==Pad2PlugSetLimit500mA){
   assert(granted && checking && pending==Pad2PlugReadVbus);
   assert(e.Kind==Pad2PlugVbusRead && e.Ok && e.Microvolts<=800000);
   limited=1;
  }
  if(a==Pad2PlugBoostOn){
   assert(granted && limited && pending==Pad2PlugSetLimit500mA);
   assert(e.Kind==Pad2PlugLimitDone && e.Ok && starts<5);
   starts++;observed++;granted=limited=0;
  }
  if(e.Kind==Pad2PlugVbusRead){checking=0;if(e.Microvolts>800000)granted=0;}
  if(a==Pad2PlugReadVbus)checking=granted;
  if(a==Pad2PlugBoostOff)granted=checking=limited=0;
  if(e.Kind>=Pad2PlugVbusRead && e.Kind<=Pad2PlugScanDone)pending=Pad2PlugNone;
  if(a!=Pad2PlugNone)pending=a;
  if(e.Kind==Pad2PlugEnd)restart=1;
  if(!strcmp(Pad2UsbPlugStatus(&r.Policy),"Fault")){
   (void)Pad2UsbPlugStep(&r.Policy,END,r.Now);
   restart=1;
  }
 }
 assert(observed>500);
 cases++;
}
int main(void){
 happy();matrix();boundaries();failures();random_sequences();
 printf("PASS: %u USB plug policy cases\n",cases);
 return 0;
}
