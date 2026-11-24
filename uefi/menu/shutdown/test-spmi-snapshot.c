#include "Pad2SpmiSnapshot.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
typedef struct {
 uint8_t Image[0x10000],Original[0x10000];uint64_t Base;
 unsigned Reads,Envs,FailRead,ShortRead,FailEnv,ChangeRead;
 unsigned PmicReads,PmicWrites;uint8_t Enabled,Latched;
 PAD2_SPMI_SOURCE Source;PAD2_SPMI_DIAG Diag;PAD2_IRQ_SNAPSHOT Scratch;
} TEST;
static void q(TEST *t,size_t at,uint64_t value){
 for(unsigned i=0;i<8;++i)t->Image[at+i]=(uint8_t)(value>>(8*i));
}
static uint64_t environment(void *context){
 TEST *t=context;return ++t->Envs==t->FailEnv?PAD2_IRQ_DENIED:0;
}
static uint64_t read_checked(void *context,uint64_t address,size_t count,void *out,size_t *copied){
 TEST *t=context;++t->Reads;
 assert(address>=t->Base&&address-t->Base<=sizeof(t->Image)&&count<=sizeof(t->Image)-(address-t->Base));
 if(t->Reads==t->FailRead)return PAD2_IRQ_DEVICE;
 if(t->Reads==t->ChangeRead)t->Image[0x7870]^=1;
 size_t n=count-(t->Reads==t->ShortRead);
 memcpy(out,t->Image+(address-t->Base),n);*copied=n;return 0;
}
static uint64_t snapshot(void *context,PAD2_IRQ_SNAPSHOT *out){
 TEST *t=context;return Pad2SpmiSnapshot(&t->Source,out,&t->Scratch,&t->Diag);
}
static uint64_t read_pmic(void *context,PAD2_IRQ_TARGET target,uint16_t address,uint8_t *value,uint32_t *bytes){
 TEST *t=context;++t->PmicReads;assert(target.Bus==0&&target.Slave==0&&target.Peripheral==0x1300);
 assert(address==0x1315||address==0x1318);*bytes=1;*value=address==0x1315?t->Enabled:t->Latched;return 0;
}
static uint64_t write_pmic(void *context,PAD2_IRQ_TARGET target,uint16_t address,uint8_t value){
 TEST *t=context;++t->PmicWrites;assert(target.Bus==0&&target.Slave==0&&target.Peripheral==0x1300);
 assert(address==0x1316||address==0x1314);
 if(address==0x1316)t->Enabled&=(uint8_t)~value;else t->Latched&=(uint8_t)~value;return 0;
}
static void setup(TEST *t,uint64_t base){
 memcpy(t->Image,t->Original,sizeof(t->Image));t->Base=base;
 t->Reads=t->Envs=t->FailRead=t->ShortRead=t->FailEnv=t->ChangeRead=0;
 t->PmicReads=t->PmicWrites=0;t->Enabled=3;t->Latched=8;
 t->Source=(PAD2_SPMI_SOURCE){t,base,sizeof(t->Image),environment,read_checked};
 q(t,0x7658,base+0x71f0);q(t,0x71f0+24,base+0x7160);t->Image[0x72e8]=1;
 for(unsigned bus=0;bus<2;++bus){
  size_t at=bus?0x71a8:0x7160,heads=bus?0x8d70:0x7670,records=bus?0x8f70:0x7870;
  q(t,at+24,base+heads);q(t,at+32,base+records);q(t,at+40,base+0x7110);q(t,at+48,base+(bus?0x7148:0x7124));
  for(unsigned i=0;i<256;++i){t->Image[heads+2*i]=0;t->Image[heads+2*i+1]=4;}
  memset(t->Image+records,0,(bus?128:896)*6);
 }
 t->Image[0x7670+0x13*2+1]=0;t->Image[0x7871]=0x20;t->Image[0x7875]=4;
}
static int zero(const void *p,size_t n){const uint8_t *b=p;for(size_t i=0;i<n;++i)if(b[i])return 0;return 1;}
int main(int argc,char **argv){
 assert(argc==2);TEST t={0};FILE *f=fopen(argv[1],"rb");assert(f);
 size_t size=fread(t.Original,1,sizeof(t.Original),f);assert(size==45056&&feof(f));fclose(f);
 PAD2_IRQ_SNAPSHOT out,scratch;unsigned cases=0;
 for(unsigned relocation=0;relocation<2;++relocation){uint64_t base=relocation?UINT64_C(0x140000000):UINT64_C(0x40000000);
  setup(&t,base);assert(!Pad2SpmiSnapshot(&t.Source,&out,&scratch,&t.Diag));
  assert(out.Buses[0].ChannelCount==896&&out.Buses[1].ChannelCount==128);++cases;
  unsigned reads=t.Reads;
  for(unsigned kind=0;kind<2;++kind)for(unsigned at=1;at<=reads;++at){
   setup(&t,base);if(kind)t.ShortRead=at;else t.FailRead=at;
   assert(Pad2SpmiSnapshot(&t.Source,&out,&scratch,&t.Diag));
   assert(t.Diag.Failure==Pad2SnapReadFailed&&zero(&out,sizeof(out))&&zero(&scratch,sizeof(scratch)));++cases;
  }
  for(unsigned at=1;at<=4;++at){setup(&t,base);t.FailEnv=at;
   assert(Pad2SpmiSnapshot(&t.Source,&out,&scratch,&t.Diag)&&t.Diag.Failure==Pad2SnapEnvironment);++cases;
  }
  for(unsigned i=0;i<4;++i){setup(&t,base);t.Image[Pad2SpmiCodePins[i].Offset]^=1;
   assert(Pad2SpmiSnapshot(&t.Source,&out,&scratch,&t.Diag)&&t.Diag.Failure==Pad2SnapCode);++cases;
  }
  setup(&t,base);t.ChangeRead=reads/2+1;
  assert(Pad2SpmiSnapshot(&t.Source,&out,&scratch,&t.Diag)&&t.Diag.Failure==Pad2SnapChanged);++cases;
  size_t corrupt[]={0x7658,0x71f0,0x71f0+18,0x7160+23,0x71a8+23,0x7160+24,0x71a8+32,0x7124,0x7148+8,0x7110};
  for(unsigned i=0;i<sizeof(corrupt)/sizeof(*corrupt);++i){setup(&t,base);t.Image[corrupt[i]]^=1;
   assert(Pad2SpmiSnapshot(&t.Source,&out,&scratch,&t.Diag)&&t.Diag.Failure==Pad2SnapLayout);++cases;
  }
  setup(&t,base);PAD2_IRQ_BINDING binding;PAD2_IRQ_PLATFORM platform={&t,snapshot,read_pmic,write_pmic};
  PAD2_IRQ_TARGET target={0,0,0x1300};
  assert(!Pad2BindingPrepare(&binding,&platform,&target,1)&&!t.PmicWrites);
  assert(!Pad2BindingExecute(&binding,1,1,1)&&binding.Plan.Completed&&t.PmicWrites==2&&!t.Enabled&&!t.Latched);++cases;
  setup(&t,base);t.Image[0x7871]=0; /* native write ownership alone */
  assert(Pad2BindingPrepare(&binding,&platform,&target,1)&&!t.PmicReads&&!t.PmicWrites);++cases;
 }
 setup(&t,UINT64_C(0xffffffffffff0000));t.Source.ImageSize=0x10000;
 assert(Pad2SpmiSnapshot(&t.Source,&out,&scratch,&t.Diag)&&!t.Reads);++cases;
 printf("PASS: %u native-layout snapshot/composed-cleanup cases at two relocation bases; no device IO\n",cases);
}
