#!/usr/bin/env python3
"""Host test of the d16 diagnostic USB session log: ring, gate intake, tokens and the
Linux command-line append. The firmware functions are cut from the real sources and
compiled with small host stand-ins for EDK II helpers."""
import re,subprocess,sys,tempfile
from pathlib import Path
here=Path(__file__).resolve().parent
session=(here/'Pad2UsbPowerSession.h').read_text()
menu=(here/'../storage/Pad2ManagedMenu.h').read_text()
def cut(text,start,end):
    a=text.index(start);b=text.index(end,a);return text[a:b]
log=cut(session,'#ifdef PAD2_USB_PMIC_EVENTS_RVA\n#define PAD2_USB_LOG 96','#define PAD2_USB_LOG_ADD(K,V) Pad2UsbLogAdd')
append=cut(menu,'STATIC VOID Pad2UsbLogAppend(','#endif\n/* End the USB session')
prelude=r'''
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STATIC static
#define CONST const
#define EFIAPI
#define TRUE 1
#define FALSE 0
typedef char CHAR8;typedef unsigned short CHAR16;typedef size_t UINTN;typedef uint64_t UINT64;
typedef uint32_t UINT32;typedef uint8_t UINT8;typedef UINTN EFI_STATUS;typedef UINTN EFI_TPL;typedef int BOOLEAN;
typedef void VOID;
#define EFI_SUCCESS 0
#define EFI_COMPROMISED_DATA 33
#define EFI_OUT_OF_RESOURCES 9
#define TPL_NOTIFY 16
#define PAD2_USB_PMIC_EVENTS_RVA 0x40
static UINT64 now;static EFI_TPL tpl=4;static int raises;
static UINT64 Pad2UsbPlugClockMs(void){return now;}
static EFI_TPL RaiseTPL(EFI_TPL t){EFI_TPL o=tpl;assert(t>=tpl);tpl=t;raises++;return o;}
static void RestoreTPL(EFI_TPL t){tpl=t;}
static struct{EFI_TPL(*RaiseTPL)(EFI_TPL);void(*RestoreTPL)(EFI_TPL);}bs={RaiseTPL,RestoreTPL},*gBS=&bs;
static UINT64 gate[34];static UINTN gateCalls;
static EFI_STATUS events(UINT64 *o){gateCalls++;memcpy(o,gate,sizeof(gate));return 0;}
static struct{UINT8 *PmicBase;BOOLEAN Powered;}mPad2UsbPower;
static struct{int Phase;UINT32 Disks;}mPad2UsbPlug;
static UINTN AsciiSPrint(CHAR8 *o,UINTN n,const CHAR8 *f,...){
  char g[64];UINTN j=0;for(UINTN i=0;f[i]&&j<60;++i){if(f[i]=='%'&&f[i+1]=='a'){g[j++]='%';g[j++]='s';++i;}
   else if(f[i]=='%'&&f[i+1]=='l'&&f[i+2]=='x'){g[j++]='%';g[j++]='l';g[j++]='l';g[j++]='x';i+=2;}else g[j++]=f[i];}
  g[j]=0;va_list a;va_start(a,f);int r=vsnprintf(o,n,g,a);va_end(a);return r<0?0:(UINTN)r;}
static int stopped;static void Pad2Stop(const void *s,EFI_STATUS e){(void)s;(void)e;stopped=1;abort();}
static void *AllocateZeroPool(UINTN n){return calloc(1,n);}
static void CopyMem(void *d,const void *s,UINTN n){memcpy(d,s,n);}
'''
test=r'''
static CHAR16 *wide(const char *s){UINTN n=strlen(s);CHAR16 *w=calloc(n+1,2);for(UINTN i=0;i<n;++i)w[i]=(unsigned char)s[i];return w;}
static char *narrow(const CHAR16 *w,UINTN bytes){UINTN n=bytes/2;char *s=calloc(n+1,1);for(UINTN i=0;i<n;++i){assert(w[i]<128);s[i]=(char)w[i];}return s;}
int main(void){
  /* point the gate call at our host function */
  mPad2UsbPower.PmicBase=(UINT8 *)((uintptr_t)events-PAD2_USB_PMIC_EVENTS_RVA);
  /* 1. empty log: nothing appended */
  CHAR16 *c=wide("console=tty0");UINTN b=13*2;Pad2UsbLogAppend(&c,&b);assert(b==26);
  /* 2. gate intake: two notices, one at a time, then a ring overrun */
  now=1000;mPad2UsbLogStart=1000;Pad2UsbLogAdd('b',0);
  gate[0]=0x5041443255504556ULL;gate[1]=1;gate[2]=(2ULL<<56)|(16ULL<<48)|(7ULL<<32)|0x55;
  now=1234;Pad2UsbLogGate();assert(mPad2UsbLogCount==2&&mPad2UsbLogSeq==1&&tpl==4);
  Pad2UsbLogGate();assert(mPad2UsbLogCount==2); /* nothing new */
  gate[1]=2;gate[3]=(1ULL<<56)|(16ULL<<48)|(7ULL<<32)|0x51;Pad2UsbLogGate();assert(mPad2UsbLogCount==3);
  char t[48];Pad2UsbLogToken(1,t,sizeof t);assert(!strcmp(t,"2.n2/10/7/55"));
  Pad2UsbLogToken(2,t,sizeof t);assert(!strcmp(t,"2.n1/10/7/51"));
  gate[1]=40;Pad2UsbLogGate();assert(mPad2UsbLogSeq==40&&mPad2UsbLogCount==3+1+32);
  Pad2UsbLogToken(3,t,sizeof t);assert(!strcmp(t,"2.x6"));
  /* 3. state changes are logged once each */
  UINTN n=mPad2UsbLogCount;mPad2UsbPlug.Phase=9;Pad2UsbLogState(1,1);assert(mPad2UsbLogCount==n+4);
  Pad2UsbLogState(1,1);assert(mPad2UsbLogCount==n+4);
  Pad2UsbLogState(1,0);assert(mPad2UsbLogCount==n+5);Pad2UsbLogToken(n+4,t,sizeof t);assert(!strcmp(t,"2.s2"));
  /* 4. ring keeps the newest 96 */
  for(int i=0;i<200;++i){now+=100;Pad2UsbLogAdd('r',i);}
  Pad2UsbLogToken(mPad2UsbLogCount-1,t,sizeof t);assert(!strcmp(t,"202.rc7"));
  /* 5. append: fixed parameters, newest entries in order, within 2000 characters */
  Pad2UsbLogAppend(&c,&b);char *s=narrow(c,b);UINTN len=strlen(s);
  assert(b==(len+1)*2&&len<=2000);
  const char *head="console=tty0 loglevel=7 chboot.usblog=";
  assert(!strncmp(s,head,strlen(head)));
  assert(strstr(s,"202.rc7")&&s[len-1]=='7');
  char *list=s+strlen(head);assert(!strchr(list,' '));
  /* entries are chronological and contiguous up to the newest */
  int last=-1,count=0;for(char *p=strtok(list,",");p;p=strtok(NULL,",")){int v;if(sscanf(p,"%*u.r%x",&v)==1){assert(last<0||v==last+1);last=v;}count++;}
  assert(last==199&&count==96);
  /* 6. a long existing line leaves only what fits */
  char big[1901];memset(big,'a',1900);big[1900]=0;CHAR16 *c2=wide(big);UINTN b2=1901*2;
  Pad2UsbLogAppend(&c2,&b2);s=narrow(c2,b2);assert(strlen(s)<=2000&&strstr(s,"chboot.usblog=")&&strstr(s,"202.rc7"));
  /* 7. no room at all: unchanged */
  char huge[1980];memset(huge,'a',1979);huge[1979]=0;CHAR16 *c3=wide(huge);UINTN b3=1980*2;
  Pad2UsbLogAppend(&c3,&b3);assert(b3==1980*2);
  printf("PASS: USB session log (ring, gate intake, tokens, command line) %d entries\n",count);
}
'''
src=prelude+log+'#endif\n'+append+test
with tempfile.TemporaryDirectory() as d:
    c=Path(d)/'t.c';c.write_text(src);exe=Path(d)/'t'
    subprocess.run(['cc','-Wall','-Wno-unused-function','-Werror','-o',str(exe),str(c)],check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
