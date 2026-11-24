/* Host render of the firmware Shelf layout (uefi/menu/storage/Pad2ManagedMenu.h). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
typedef uint8_t UINT8; typedef uint16_t UINT16; typedef uint32_t UINT32; typedef uint64_t UINT64;
typedef int16_t INT16; typedef int32_t INT32; typedef intptr_t INTN; typedef uintptr_t UINTN;
typedef char CHAR8; typedef unsigned char BOOLEAN;
#define STATIC static
#define VOID void
#define CONST const
#define TRUE 1
#define FALSE 0
#define AsciiStrLen strlen
#define CopyMem(d,s,n) memcpy((d),(s),(n))
static void AsciiSPrint(char *o,size_t n,const char *f,...){char g[128];size_t j=0;for(size_t i=0;f[i]&&j<127;i++){if(f[i]=='%'&&f[i+1]=='a'){g[j++]='%';g[j++]='s';i++;}else g[j++]=f[i];}g[j]=0;va_list v;va_start(v,f);vsnprintf(o,n,g,v);va_end(v);}
#include "Pad2MenuRender.h"
/* stubs for the entry registry */
static BOOLEAN mPad2Managed=1;
static struct { UINTN Count; } mPad2Entries;
static UINTN UsbCount;
#define PAD2_SHELF_IS_USB(I) ((I)>=mPad2Entries.Count && (I)<mPad2Entries.Count+UsbCount)
static const char *Names[8]; static int Kinds[8];
static const UINT8 *Pad2Entry(UINTN I,UINTN *B){*B=I;return (const UINT8*)0;}
static INTN Pad2EntryKind(const UINT8 *E,UINTN B){(void)E;return Kinds[B];}
static const char *Pad2PowerLabel(UINTN A){return A==0?"Reboot":A==1?"Shut down":"Fastboot";}
static void Pad2EntryLabel(UINTN I,CHAR8 L[64]){ if(I>=mPad2Entries.Count+UsbCount){strcpy(L,Pad2PowerLabel(I-mPad2Entries.Count-UsbCount));return;} strcpy(L,Names[I]); }
static UINT32 LivePixels[PAD2_UI_WIDTH*PAD2_UI_HEIGHT],Front[PAD2_UI_WIDTH*PAD2_UI_HEIGHT];
static UINT32 *mPad2MenuFront;
static BOOLEAN mPad2MenuDirty;
#define PAD2_SHELF_LIVE LivePixels
static void WriteBackDataCacheRange(UINT32 *Row,UINTN Bytes);
#include "shelf-part.h" /* extracted by render-shelf.sh */
static UINTN FlushedRows, FullFlushes;
static void WriteBackDataCacheRange(UINT32 *Row,UINTN Bytes){
  if(Row==LivePixels && Bytes==sizeof(LivePixels)){++FullFlushes;return;}
  assert(Row==LivePixels+(PAD2_SHELF_NOTICE_Y+FlushedRows%PAD2_SHELF_NOTICE_H)*PAD2_UI_WIDTH+PAD2_SHELF_NOTICE_X);
  assert(Bytes==PAD2_SHELF_NOTICE_W*sizeof(UINT32));
  ++FlushedRows;
}
static void save(const char *path){FILE *f=fopen(path,"wb");fprintf(f,"P6 3000 2120 255\n");for(int i=0;i<3000*2120;i++){unsigned c=LivePixels[i];fputc(c>>16&255,f);fputc(c>>8&255,f);fputc(c&255,f);}fclose(f);}
static void starting(UINTN Kind,const char *Text,const char *Path){
  UINTN Before=FullFlushes;
  mPad2MenuDirty=FALSE;mPad2StartKind=Kind;
  Pad2ShelfStarting(Text);
  assert(mPad2MenuDirty && FullFlushes==Before+1);
  save(Path);
}
int main(int argc,char **argv){
#ifdef PAD2_ONEPLUS_SPLASH
  assert(argc==4);
  starting(Pad2KindAndroid,"Starting Android",argv[1]);
  starting(Pad2KindLinux,"Starting Debian",argv[2]);
  starting(Pad2KindEfi,"Starting UEFI Shell",argv[3]);
  return 0;
#endif
  assert(argc==9);
  /* 1: typical, countdown */
  Names[0]="OxygenOS";Kinds[0]=0;Names[1]="Debian";Kinds[1]=1;Names[2]="UEFI Shell";Kinds[2]=2;
  mPad2Entries.Count=3;mPad2ShelfCount=3;mPad2BarLit=250;
  Pad2ShelfDraw(LivePixels,0,6,"OxygenOS starts in 4 s");save(argv[1]);
  /* 2: two entries, Fastboot selected, Android unavailable, red notice */
  mPad2Entries.Count=2;mPad2ShelfCount=2;mPad2BarLit=0;mPad2ShelfAndroidReady=0;mPad2StatusMuted=0;
  Pad2ShelfDraw(LivePixels,4,5,"Recovery/fastbootd requested: can't start here. Choose Linux.");save(argv[2]);
  /* 3: many entries, page 2, long name */
  static const char *N3[]={"OxygenOS","Debian","Debian (previous kernel 7.3.0-129)","postmarketOS","UEFI Shell","memtest86+"};
  int K3[]={0,1,1,1,2,2};for(int i=0;i<6;i++){Names[i]=N3[i];Kinds[i]=K3[i];}
  mPad2Entries.Count=6;mPad2ShelfCount=6;mPad2ShelfAndroidReady=1;mPad2StatusMuted=1;
  Pad2ShelfDraw(LivePixels,4,9,NULL);save(argv[3]);
  /* 4: starting screen */
  starting(Pad2KindLinux,"Starting Debian",argv[4]);
  starting(Pad2KindEfi,"Starting UEFI Shell",argv[8]);
  /* Direct scanout for the first busy frame, then exercise the cached path. */
  mPad2Entries.Count=mPad2ShelfCount=2;
  Pad2ShelfDraw(LivePixels,0,5,NULL);
  memcpy(Front,LivePixels,sizeof(LivePixels));
  Pad2ShelfBusy("Looking for removable disks...",0);
  assert(FlushedRows==PAD2_SHELF_NOTICE_H);
  mPad2MenuFront=Front;
  for(UINTN Frame=1;Frame<=12;++Frame)Pad2ShelfBusy("Looking for removable disks...",Frame);
  assert(FlushedRows==13*PAD2_SHELF_NOTICE_H && !memcmp(LivePixels,Front,sizeof(LivePixels)));
  save(argv[5]);
  Pad2ShelfBusyClear();
  Pad2ShelfDraw(Front,0,5,NULL);
  assert(!memcmp(LivePixels,Front,sizeof(LivePixels)));
  Pad2ShelfHintLine("Plug in a disk");
  assert(FlushedRows==15*PAD2_SHELF_NOTICE_H && !memcmp(LivePixels,Front,sizeof(LivePixels)));
  save(argv[7]);
  Names[2]="SanDisk 3.2Gen1";Names[3]="EFI BOOT";
  UsbCount=2;mPad2ShelfCount=4;
  Pad2ShelfDraw(LivePixels,3,7,NULL);save(argv[6]);
  return 0;
}
