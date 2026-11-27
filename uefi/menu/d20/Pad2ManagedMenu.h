/* Read-only ESP boot registry. No SetVariable or firmware storage writes. */
#include "Pad2BootImport.h"
#ifdef PAD2_USB_MENU
#include "Pad2UsbMenu.h"
#endif
#ifdef PAD2_POWER_ACTIONS
#include "Pad2PowerActions.h"
#endif
#if defined(PAD2_USB_MENU) && defined(PAD2_USB_HOST) && defined(PAD2_USB_FIRMWARE) && defined(PAD2_STOCK_UFS)
/* Daily menu: one "Removable disks" tile until the USB session starts; then one
 * tile per disk found, updated on plug/unplug (Pad2UsbPlug.h). No diagnostics tile. */
#define PAD2_USB_DAILY 1
STATIC BOOLEAN Pad2UsbSessionUp(VOID){return mPad2UsbHostActive && mPad2UsbPower.Started;}
STATIC UINTN Pad2UsbTiles(VOID){return Pad2UsbSessionUp()?mPad2UsbCount:(mPad2UsbHostAttempted?0:1);}
#elif defined(PAD2_USB_MENU)
#define Pad2UsbTiles() (mPad2UsbCount+2)
#endif
STATIC UINT8 mPad2EntrySlots[2][PAD2_STORE_SLOT_BYTES];
STATIC PAD2_BOOT_IMPORT mPad2Entries;
STATIC BOOLEAN mPad2Managed;
STATIC CHAR8 *mPad2EntryWarning;
STATIC CONST UINT8 mPad2PlatformId[16]={0x92,0x78,0xf9,0xc9,0x5b,0xd2,0x59,0x4e,0x95,0xa6,0x09,0x3b,0x1f,0xa9,0x0f,0xc8};

STATIC INTN Pad2EntryKind(CONST UINT8 *Option,UINTN Bytes) {
  PAD2_LOAD_OPTION_VIEW V;
  if(!Pad2LoadOptionView(Option,Bytes,&V))return -1;
  CONST UINT8 *P=Option+V.FilePathOffset;
  if(V.FilePathBytes==25 && P[0]==4 && P[1]==3 && Pad2Lo16(P+2)==21 &&
     CompareMem(P+4,mPad2PlatformId,16)==0 && P[20]<=1 && V.OptionalBytes==0)
    return P[20]; /* 0=Android, 1=Linux; otherwise ordinary EFI device path. */
  return 2;
}
STATIC VOID Pad2ImportEntries(EFI_HANDLE Esp) {
  EFI_GUID Guid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs=NULL;EFI_FILE_PROTOCOL *Root=NULL;
  enum Pad2ImportRead Reads[2];VOID *Data=NULL;
  CHAR16 *Names[2]={L"\\EFI\\PAD2\\BOOT0.BIN",L"\\EFI\\PAD2\\BOOT1.BIN"};
  mPad2Managed=FALSE;mPad2EntryWarning=NULL;
  EFI_STATUS Status=gBS->HandleProtocol(Esp,&Guid,(VOID **)&Fs);
  if(EFI_ERROR(Status)){mPad2EntryWarning="Saved entries unavailable. Using recovery choices.";return;}
  Status=Fs->OpenVolume(Fs,&Root);
  if(EFI_ERROR(Status)){mPad2EntryWarning="Cannot open saved entries. Using recovery choices.";return;}
  for(UINTN I=0;I<2;++I) {
    ZeroMem(mPad2EntrySlots[I],PAD2_STORE_SLOT_BYTES);
    Status=Pad2ReadBoundedFile(Root,Names[I],PAD2_STORE_SLOT_BYTES,&Data);
    Reads[I]=Status==EFI_NOT_FOUND?Pad2ImportReadMissing:EFI_ERROR(Status)?Pad2ImportReadError:Pad2ImportReadOk;
    if(!EFI_ERROR(Status)){CopyMem(mPad2EntrySlots[I],Data,PAD2_STORE_SLOT_BYTES);gBS->FreePool(Data);Data=NULL;}
  }
  Status=Root->Close(Root);
  if(EFI_ERROR(Status)){mPad2EntryWarning="Saved-entry close failed. Using recovery choices.";return;}
  enum Pad2ImportStatus Result=Pad2BootImportReadOnly(mPad2EntrySlots,Reads,&mPad2Entries);
  if(Result==Pad2ImportAbsent)return;
  if(Result!=Pad2ImportOk || !mPad2Entries.Count ||
     (mPad2Entries.Registry.HasTimeout && mPad2Entries.Registry.Timeout>60)) {
    mPad2EntryWarning=Result==Pad2ImportNeedsWritableBootNext?
      "One-time boot unsupported. Using recovery choices.":"Saved entries invalid. Using recovery choices.";
    return;
  }
  mPad2Managed=TRUE;
}
STATIC CONST UINT8 *Pad2Entry(UINTN Index,UINTN *Bytes) {
  UINTN I=mPad2Entries.Sequence[Index];*Bytes=mPad2Entries.Registry.OptionBytes[I];
  return mPad2Entries.Registry.Option[I];
}
STATIC VOID Pad2EntryLabel(UINTN Index,CHAR8 Label[64]) {
#if defined(PAD2_POWER_ACTIONS) || defined(PAD2_USB_MENU)
  UINTN BootCount=mPad2Managed?mPad2Entries.Count:2;
#endif
#ifdef PAD2_USB_DAILY
  if(Index>=BootCount && Index<BootCount+Pad2UsbTiles()){
    UINTN U=Index-BootCount;
    if(!Pad2UsbSessionUp())AsciiStrCpyS(Label,64,"Removable disks");
    else if(mPad2UsbNames[U][0])AsciiStrCpyS(Label,64,mPad2UsbNames[U]);
    else AsciiSPrint(Label,64,"USB disk %u",(UINT32)(U+1));
    return;
  }
  BootCount+=Pad2UsbTiles();
#elif defined(PAD2_USB_MENU)
  if(Index>=BootCount && Index<BootCount+mPad2UsbCount){AsciiSPrint(Label,64,"USB boot %u",(UINT32)(Index-BootCount+1));return;}
  if(Index==BootCount+mPad2UsbCount){
#ifdef PAD2_USB_HOST
#ifdef PAD2_STOCK_UFS
    AsciiStrCpyS(Label,64,mPad2UsbHostActive?"Rescan removable disks":"Removable disks");
#else
    AsciiStrCpyS(Label,64,mPad2UsbHostActive?"Rescan USB drives":"Start USB boot");
#endif
#else
    AsciiStrCpyS(Label,64,"Rescan USB drives");
#endif
    return;}
  if(Index==BootCount+mPad2UsbCount+1){AsciiStrCpyS(Label,64,"USB diagnostics");return;}
  BootCount+=mPad2UsbCount+2;
#endif
#ifdef PAD2_POWER_ACTIONS
  if(Index>=BootCount){AsciiStrCpyS(Label,64,Pad2PowerLabel(Index-BootCount));return;}
#endif
  if(!mPad2Managed){AsciiStrCpyS(Label,64,Index==0?"Android":"Linux");return;}
  UINTN Bytes;CONST UINT8 *Option=Pad2Entry(Index,&Bytes);PAD2_LOAD_OPTION_VIEW V;
  if(!Pad2LoadOptionView(Option,Bytes,&V)){AsciiStrCpyS(Label,64,"Invalid entry");return;}
  UINTN N=0;
  for(UINTN I=0;I+2<V.DescriptionBytes && N<60;I+=2){UINT16 C=Pad2Lo16(Option+V.DescriptionOffset+I);Label[N++]=(C>=32 && C<=126)?(CHAR8)C:'?';}
  Label[N]=0;
}
/* Off-screen copies of the menu. Each paint redraws into Back, then only rows
 * that differ from Front (what was last shown) are copied to the panel, so a
 * countdown tick or a key press changes just those pixels instead of blanking
 * the whole screen. Never read the scanout buffer: it is uncached here and
 * reading it stalls button polling for seconds (v50-r1, 2026-11-17). Anything
 * else that draws (an EFI application, console text) sets mPad2MenuDirty so
 * the next paint copies every row. */
STATIC UINT32 *mPad2MenuBack,*mPad2MenuFront;
STATIC BOOLEAN mPad2MenuDirty=TRUE;
STATIC VOID Pad2ManagedPresent(UINT32 *Live,CONST UINT32 *Back,UINT32 *Front) {
  CONST UINTN Row=PAD2_UI_WIDTH*sizeof(UINT32);
  for(UINTN Y=0;Y<PAD2_UI_HEIGHT;++Y) {
    CONST UINTN O=Y*PAD2_UI_WIDTH;
    if(!mPad2MenuDirty && CompareMem(Front+O,Back+O,Row)==0)continue;
    CopyMem(Front+O,Back+O,Row);CopyMem(Live+O,Back+O,Row);WriteBackDataCacheRange(Live+O,Row);
  }
  mPad2MenuDirty=FALSE;
}
#ifdef PAD2_USB_DAILY
STATIC BOOLEAN Pad2ShelfIsUsb(UINTN I) {
  UINTN B=mPad2Managed?mPad2Entries.Count:2;
  return I>=B && I<B+Pad2UsbTiles();
}
#define PAD2_SHELF_IS_USB(I) Pad2ShelfIsUsb(I)
/* Spinner while the blocking USB start runs (~10 s): a TPL_CALLBACK timer that only
 * draws the notice strip. It stops drawing as soon as anything turns the console back
 * on (every stop path sets mPad2Quiet=FALSE before printing). */
STATIC UINTN mPad2UsbSpinFrame;
STATIC VOID EFIAPI Pad2UsbSpin(EFI_EVENT Event,VOID *Context);
#endif
/* ---- Shelf layout (owner's choice, 2026-11-17; uefi/menu/design/menu-prototypes.html, A) ----
 * Boot entries as large icons in a row (four per page), the name under each, a thin
 * countdown line and one status line; Reboot, Shut down and Fastboot as small icons with
 * text along the bottom. Panel coordinates; text Y is the baseline. Colours as the old
 * selector's. */
#include "Pad2ShelfIcons.h"
#define PAD2_SHELF_PER_PAGE 4
#define PAD2_SHELF_BAR_X 1320
#define PAD2_SHELF_BAR_Y 1500
#define PAD2_SHELF_BAR_W 360
#define PAD2_SHELF_BAR_H 6
enum { Pad2KindAndroid, Pad2KindLinux, Pad2KindEfi, Pad2KindReboot, Pad2KindPower, Pad2KindFastboot, Pad2KindUsb };
STATIC CONST UINT32 mPad2ShelfBg=0x0E0F11, mPad2ShelfOn=0xECEDEF, mPad2ShelfOff=0x34373C,
  mPad2ShelfOffText=0x666B73, mPad2ShelfGone=0x24262A, mPad2ShelfGoneText=0x4A4E55,
  mPad2ShelfMuted=0x9AA1AC, mPad2ShelfError=0xFF8A80, mPad2ShelfHint=0x44484E,
  mPad2ShelfTrack=0x1D1F22, mPad2ShelfFill=0x8A9098;
STATIC UINTN mPad2ShelfCount;          /* entries on the shelf; power actions follow */
STATIC BOOLEAN mPad2ShelfAndroidReady=TRUE;
STATIC BOOLEAN mPad2StatusMuted=TRUE;  /* countdown/progress grey; notices red */
STATIC UINTN mPad2BarLit;              /* lit pixels of the countdown line */
STATIC UINTN mPad2StartKind=Pad2KindEfi;

STATIC BOOLEAN Pad2EntryIsLinuxUki(CONST UINT8 *Option,UINTN Bytes) {
  STATIC CONST CHAR8 Prefix[]="\\efi\\linux\\";
  PAD2_LOAD_OPTION_VIEW V;
  if(!Pad2LoadOptionView(Option,Bytes,&V))return FALSE;
  CONST UINT8 *P=Option+V.FilePathOffset;
  if(V.FilePathBytes<76 || P[0]!=4 || P[1]!=1 || Pad2Lo16(P+2)!=42 ||
     P[40]!=2 || P[41]!=2 || P[42]!=4 || P[43]!=4)return FALSE;
  UINTN FileBytes=Pad2Lo16(P+44);
  if(FileBytes<30 || FileBytes+46!=V.FilePathBytes || ((FileBytes-4)&1))return FALSE;
  for(UINTN I=0;I<11;++I){
    UINT16 C=Pad2Lo16(P+46+I*2);
    if(C=='/')C='\\';
    else if(C>='A' && C<='Z')C=(UINT16)(C+32);
    if(C!=(UINT16)(UINT8)Prefix[I])return FALSE;
  }
  return TRUE;
}
STATIC UINTN Pad2ShelfKind(UINTN I) {
  if(I>=mPad2ShelfCount){UINTN A=I-mPad2ShelfCount;return A==0?Pad2KindReboot:A==1?Pad2KindPower:Pad2KindFastboot;}
  /* Optional PAD2_SHELF_IS_USB(I) matches discovered disks in
   * [BootCount, BootCount + mPad2UsbCount), excluding rescan and diagnostics.
   * Without the hook, keep the existing entry classification. */
#ifdef PAD2_SHELF_IS_USB
  if(PAD2_SHELF_IS_USB(I))return Pad2KindUsb;
#endif
  if(!mPad2Managed)return I==0?Pad2KindAndroid:Pad2KindLinux;
  if(I<mPad2Entries.Count){UINTN B=0;CONST UINT8 *E=Pad2Entry(I,&B);INTN K=Pad2EntryKind(E,B);
    return K==0?Pad2KindAndroid:(K==1 || Pad2EntryIsLinuxUki(E,B))?Pad2KindLinux:Pad2KindEfi;}
  return Pad2KindEfi;                  /* USB pseudo-entries (research builds) */
}
STATIC CONST UINT8 *Pad2ShelfIcon(UINTN Kind,UINTN *Size) {
  switch(Kind){
  case Pad2KindAndroid: *Size=PAD2_ICON_ANDROID_SIZE;return mPad2IconAndroid;
  case Pad2KindLinux: *Size=PAD2_ICON_LINUX_SIZE;return mPad2IconLinux;
  case Pad2KindUsb: *Size=PAD2_ICON_USB_SIZE;return mPad2IconUsb;
  case Pad2KindReboot: *Size=PAD2_ICON_REBOOT_SIZE;return mPad2IconReboot;
  case Pad2KindPower: *Size=PAD2_ICON_POWER_SIZE;return mPad2IconPower;
  case Pad2KindFastboot: *Size=PAD2_ICON_FASTBOOT_SIZE;return mPad2IconFastboot;
  default: *Size=PAD2_ICON_EFI_SIZE;return mPad2IconEfi;
  }
}
STATIC UINT32 Pad2ShelfBlend(UINT32 Bg,UINT32 Fg,UINT32 A,UINT32 Max) {
  UINT32 R=0;
  for(UINT32 Shift=0;Shift<24;Shift+=8){
    UINT32 B=(Bg>>Shift)&255,F=(Fg>>Shift)&255;
    R|=((B*(Max-A)+F*A+Max/2)/Max)<<Shift;
  }
  return R;
}
/* A 4-bit mask scaled to Dst x Dst at (X,Y), 2x2 samples per pixel, over its whole box. */
STATIC VOID Pad2ShelfMask(UINT32 *Fb,UINTN Kind,INTN X,INTN Y,UINTN Dst,UINT32 Fg) {
  UINTN Src;CONST UINT8 *M=Pad2ShelfIcon(Kind,&Src);UINTN Stride=(Src+1)/2;
  UINT32 Lut[61];
  for(UINT32 A=0;A<61;++A)Lut[A]=Pad2ShelfBlend(mPad2ShelfBg,Fg,A,60);
  for(UINTN Dy=0;Dy<Dst;++Dy){
    INTN Py=Y+(INTN)Dy;if(Py<0 || Py>=PAD2_UI_HEIGHT)continue;
    UINTN Sy0=(2*Dy*Src)/(2*Dst),Sy1=((2*Dy+1)*Src)/(2*Dst);
    for(UINTN Dx=0;Dx<Dst;++Dx){
      INTN Px=X+(INTN)Dx;if(Px<0 || Px>=PAD2_UI_WIDTH)continue;
      UINTN Sx0=(2*Dx*Src)/(2*Dst),Sx1=((2*Dx+1)*Src)/(2*Dst);
      #define PAD2_NIB(SX,SY) ((M[(SY)*Stride+((SX)>>1)]>>(((SX)&1)?0:4))&15)
      UINT32 A=PAD2_NIB(Sx0,Sy0)+PAD2_NIB(Sx1,Sy0)+PAD2_NIB(Sx0,Sy1)+PAD2_NIB(Sx1,Sy1);
      #undef PAD2_NIB
      Fb[Py*PAD2_UI_WIDTH+Px]=Lut[A];
    }
  }
}
STATIC INTN Pad2ShelfWidth(CONST CHBOOT_FONT *F,CONST CHAR8 *S) {
  INTN W=0;
  for(;*S;++S){UINTN C=(UINT8)*S;if(C<32 || C>126)C='?';W+=ChFontGlyphs[F->FirstGlyph+C-32].Advance;}
  return W;
}
/* A name wider than MaxW is cut with "..." so it never runs into a neighbour. */
/* Room for a whole notice line (160-byte messages); a cut by capacity or width shows "...". */
#define PAD2_SHELF_FIT 164
STATIC VOID Pad2ShelfFit(CHAR8 T[PAD2_SHELF_FIT],CONST CHBOOT_FONT *F,CONST CHAR8 *S,INTN MaxW) {
  UINTN N=AsciiStrLen(S);BOOLEAN Cut=N>PAD2_SHELF_FIT-5;
  if(Cut)N=PAD2_SHELF_FIT-5;
  CopyMem(T,S,N);T[N]=0;
  if(Cut||Pad2ShelfWidth(F,T)>MaxW){
    while(N>0){CHAR8 U[PAD2_SHELF_FIT];CopyMem(U,T,N);CopyMem(U+N,"...",4);if(Pad2ShelfWidth(F,U)<=MaxW){CopyMem(T,U,N+4);break;}T[--N]=0;}
  }
}
/* Centred on Cx; a name wider than MaxW is cut with "..." so it never runs into a neighbour. */
STATIC VOID Pad2ShelfCentred(UINT32 *Fb,CONST CHBOOT_FONT *F,CONST CHAR8 *S,INTN Cx,INTN Base,INTN MaxW,UINT32 Fg) {
  CHAR8 T[PAD2_SHELF_FIT];Pad2ShelfFit(T,F,S,MaxW);
  Pad2Text(Fb,F,T,(int)(Cx-Pad2ShelfWidth(F,T)/2),(int)Base,Fg,mPad2ShelfBg);
}
/* The status line sits below the countdown track. Leave room for glyph
 * bearings and descenders on both sides of the baseline. */
#define PAD2_SHELF_NOTICE_BASE 1630
#define PAD2_SHELF_NOTICE_X 192
#define PAD2_SHELF_NOTICE_Y 1574
#define PAD2_SHELF_NOTICE_W 2616
#define PAD2_SHELF_NOTICE_H 80
#ifndef PAD2_SHELF_LIVE
#define PAD2_SHELF_LIVE ((UINT32 *)(UINTN)0xD5100000)
#endif

STATIC VOID Pad2ShelfSpinner(UINT32 *Fb,INTN Cx,INTN Cy,UINTN Frame) {
  STATIC CONST INTN Dot[12][2]={
    {0,-26},{13,-23},{23,-13},{26,0},{23,13},{13,23},
    {0,26},{-13,23},{-23,13},{-26,0},{-23,-13},{-13,-23}
  };
  for(UINTN I=0;I<12;++I){
    UINTN Age=(Frame%12+12-I)%12;
    UINT32 Fg=Pad2ShelfBlend(mPad2ShelfOff,mPad2ShelfMuted,11-Age,11);
    for(INTN Y=-5;Y<=5;++Y)for(INTN X=-5;X<=5;++X){
      INTN R2=X*X+Y*Y;
      if(R2<31)Fb[(Cy+Dot[I][1]+Y)*PAD2_UI_WIDTH+Cx+Dot[I][0]+X]=
        R2<=20?Fg:Pad2ShelfBlend(mPad2ShelfBg,Fg,31-R2,11);
    }
  }
}
STATIC VOID Pad2ShelfNotice(CONST CHAR8 *Text,BOOLEAN Busy,UINTN Frame) {
  UINT32 *Live=PAD2_SHELF_LIVE;
  /* Keep the presenter's last-shown copy accurate without reading scanout. */
  UINT32 *Fb=mPad2MenuFront?mPad2MenuFront:Live;
  Pad2Rect(Fb,PAD2_SHELF_NOTICE_X,PAD2_SHELF_NOTICE_Y,PAD2_SHELF_NOTICE_W,PAD2_SHELF_NOTICE_H,mPad2ShelfBg);
  if(Text){
    CHAR8 Label[PAD2_SHELF_FIT];
    INTN Lead=Busy?88:0;
    Pad2ShelfFit(Label,&FontBODY,Text,2600-Lead);
    INTN Left=(PAD2_UI_WIDTH-Pad2ShelfWidth(&FontBODY,Label)-Lead)/2;
    if(Busy)Pad2ShelfSpinner(Fb,Left+32,PAD2_SHELF_NOTICE_BASE-17,Frame);
    Pad2Text(Fb,&FontBODY,Label,(int)(Left+Lead),PAD2_SHELF_NOTICE_BASE,mPad2ShelfMuted,mPad2ShelfBg);
  }
  for(UINTN Y=PAD2_SHELF_NOTICE_Y;Y<PAD2_SHELF_NOTICE_Y+PAD2_SHELF_NOTICE_H;++Y){
    UINTN O=Y*PAD2_UI_WIDTH+PAD2_SHELF_NOTICE_X;
    if(Fb!=Live)CopyMem(Live+O,Fb+O,PAD2_SHELF_NOTICE_W*sizeof(UINT32));
    WriteBackDataCacheRange(Live+O,PAD2_SHELF_NOTICE_W*sizeof(UINT32));
  }
}
STATIC VOID __attribute__((unused)) Pad2ShelfBusy(CONST CHAR8 *Text,UINTN Frame) {
  Pad2ShelfNotice(Text,TRUE,Frame);
}
STATIC VOID __attribute__((unused)) Pad2ShelfBusyClear(VOID) {
  Pad2ShelfNotice(NULL,FALSE,0);
}
STATIC VOID __attribute__((unused)) Pad2ShelfHintLine(CONST CHAR8 *Text) {
  Pad2ShelfNotice(Text,FALSE,0);
}
STATIC VOID Pad2ShelfBarRows(UINT32 *Fb) {
  for(UINTN Y=PAD2_SHELF_BAR_Y;Y<PAD2_SHELF_BAR_Y+PAD2_SHELF_BAR_H;++Y)
    for(UINTN X=0;X<PAD2_SHELF_BAR_W;++X)
      Fb[Y*PAD2_UI_WIDTH+PAD2_SHELF_BAR_X+X]=X<mPad2BarLit?mPad2ShelfFill:mPad2ShelfTrack;
}
STATIC VOID Pad2ShelfDraw(UINT32 *Fb,UINTN Selected,UINTN Count,CONST CHAR8 *Message) {
  CHAR8 Label[64],Page[24];
  UINTN Shelf=mPad2ShelfCount<Count?mPad2ShelfCount:Count,Actions=Count-Shelf;
  Pad2Rect(Fb,0,0,PAD2_UI_WIDTH,PAD2_UI_HEIGHT,mPad2ShelfBg);
  if(Shelf){
    UINTN Pages=(Shelf+PAD2_SHELF_PER_PAGE-1)/PAD2_SHELF_PER_PAGE;
    UINTN PageNo=(Selected<Shelf?Selected:Shelf-1)/PAD2_SHELF_PER_PAGE,First=PageNo*PAD2_SHELF_PER_PAGE;
    UINTN N=Shelf-First<PAD2_SHELF_PER_PAGE?Shelf-First:PAD2_SHELF_PER_PAGE;
    INTN Gap=N<=2?1120:N==3?820:640,Size=N<=2?520:440;
    for(UINTN K=0;K<N;++K){
      UINTN I=First+K,Kind=Pad2ShelfKind(I);BOOLEAN On=I==Selected;
      BOOLEAN Gone=Kind==Pad2KindAndroid && !mPad2ShelfAndroidReady;
      INTN Cx=1500+((INTN)(2*K)-(INTN)(N-1))*Gap/2;
      Pad2ShelfMask(Fb,Kind,Cx-Size/2,1150-Size,(UINTN)Size,Gone?mPad2ShelfGone:On?mPad2ShelfOn:mPad2ShelfOff);
      Pad2EntryLabel(I,Label);
      Pad2ShelfCentred(Fb,&FontITEM,Label,Cx,1310,Gap-60,Gone?mPad2ShelfGoneText:On?mPad2ShelfOn:mPad2ShelfOffText);
      if(Gone)Pad2ShelfCentred(Fb,&FontSMALL,"Unavailable",Cx,1395,Gap-60,mPad2ShelfError);
    }
    if(Pages>1){
      AsciiSPrint(Page,sizeof(Page),"%u of %u",(UINT32)PageNo+1,(UINT32)Pages);
      Pad2ShelfCentred(Fb,&FontSMALL,Page,1500,1440,600,mPad2ShelfOffText);
      if(PageNo>0)Pad2Text(Fb,&FontTITLE,"<",120,920,mPad2ShelfHint,mPad2ShelfBg);
      if(PageNo+1<Pages)Pad2Text(Fb,&FontTITLE,">",2830,920,mPad2ShelfHint,mPad2ShelfBg);
    }
  }
  Pad2ShelfBarRows(Fb);
  if(Message)Pad2ShelfCentred(Fb,&FontBODY,Message,1500,PAD2_SHELF_NOTICE_BASE,2600,mPad2StatusMuted?mPad2ShelfMuted:mPad2ShelfError);
  for(UINTN K=0;K<Actions;++K){
    UINTN I=Shelf+K;BOOLEAN On=I==Selected;
    INTN Cx=1500+((INTN)(2*K)-(INTN)(Actions-1))*280;
    Pad2ShelfMask(Fb,Pad2ShelfKind(I),Cx-130,1800,64,On?mPad2ShelfOn:mPad2ShelfHint);
    Pad2EntryLabel(I,Label);
    Pad2Text(Fb,&FontBODY,Label,(int)Cx-50,1849,On?mPad2ShelfOn:mPad2ShelfOffText,mPad2ShelfBg);
    if(On)Pad2Rect(Fb,(int)Cx-140,1890,(int)(90+Pad2ShelfWidth(&FontBODY,Label)),5,mPad2ShelfOn);
  }
  Pad2ShelfCentred(Fb,&FontSMALL,"Volume to choose, Power to start",1500,2045,2600,mPad2ShelfHint);
}
STATIC UINT32 *Pad2ManagedTarget(UINT32 *Live) {
  CONST UINTN Pages=EFI_SIZE_TO_PAGES(PAD2_UI_WIDTH*PAD2_UI_HEIGHT*sizeof(UINT32));
  if(mPad2MenuBack==NULL)mPad2MenuBack=AllocatePages(Pages);
  if(mPad2MenuFront==NULL)mPad2MenuFront=AllocatePages(Pages);
  return (mPad2MenuBack && mPad2MenuFront)?mPad2MenuBack:Live; /* no memory: draw directly */
}
STATIC VOID Pad2ManagedPaint(UINTN Selected,UINTN Count,CONST CHAR8 *Message) {
  UINT32 *Live=(UINT32 *)(UINTN)0xD5100000,*Fb=Pad2ManagedTarget(Live);
  Pad2ShelfDraw(Fb,Selected,Count,Message);
  if(Fb!=Live)Pad2ManagedPresent(Live,Fb,mPad2MenuFront);
  else WriteBackDataCacheRange(Fb,3000*2120*4);
}
/* The countdown line alone, about 30 times a second: a few thousand pixels in every copy. */
STATIC VOID Pad2ManagedBar(UINTN Lit) {
  UINT32 *Live=(UINT32 *)(UINTN)0xD5100000;
  if(Lit==mPad2BarLit)return;
  mPad2BarLit=Lit;
  if(mPad2MenuBack)Pad2ShelfBarRows(mPad2MenuBack);
  if(mPad2MenuFront)Pad2ShelfBarRows(mPad2MenuFront);
  Pad2ShelfBarRows(Live);
  for(UINTN Y=PAD2_SHELF_BAR_Y;Y<PAD2_SHELF_BAR_Y+PAD2_SHELF_BAR_H;++Y)
    WriteBackDataCacheRange(Live+Y*PAD2_UI_WIDTH+PAD2_SHELF_BAR_X,PAD2_SHELF_BAR_W*4);
}
/* After a choice: the entry's icon and "Starting <name>" until the OS draws its own screen. */
STATIC VOID Pad2ShelfStarting(CONST CHAR8 *Text) {
  UINT32 *Fb=(UINT32 *)(UINTN)0xD5100000;
  Pad2Rect(Fb,0,0,PAD2_UI_WIDTH,PAD2_UI_HEIGHT,mPad2ShelfBg);
  Pad2ShelfMask(Fb,mPad2StartKind,1300,640,400,mPad2ShelfOn);
  Pad2ShelfCentred(Fb,&FontTITLE,Text,1500,1240,2800,0xF2F5F7);
  WriteBackDataCacheRange(Fb,PAD2_UI_WIDTH*PAD2_UI_HEIGHT*4);
  mPad2MenuDirty=TRUE;
}
/* Resolve the standard HD()+File() short form against discovered filesystem
 * handles. Do not connect new controllers or scan arbitrary device paths. */
STATIC VOID *Pad2ManagedDevicePath(CONST UINT8 *Path,UINTN Bytes) {
  if(Bytes<4)return NULL;
  if(Path[0]!=4 || Path[1]!=1)return AllocateCopyPool(Bytes,Path);
  if(Bytes<50 || Pad2Lo16(Path+2)!=42 || Path[40]!=2 || Path[41]!=2 ||
     Path[42]!=4 || Path[43]!=4)return NULL;
  UINTN FileBytes=Pad2Lo16(Path+44);
  if(FileBytes<6 || FileBytes+46!=Bytes || ((FileBytes-4)&1))return NULL;
  CHAR16 *Name=AllocateCopyPool(FileBytes-4,Path+46);
  if(!Name)return NULL;
  EFI_GUID FsGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
  EFI_HANDLE *Handles=NULL,Match=NULL;UINTN Count=0;BOOLEAN Duplicate=FALSE;
  EFI_STATUS Status=gBS->LocateHandleBuffer(ByProtocol,&FsGuid,NULL,&Count,&Handles);
  if(!EFI_ERROR(Status))for(UINTN I=0;I<Count;++I) {
    EFI_DEVICE_PATH_PROTOCOL *Node=DevicePathFromHandle(Handles[I]);
    if(!Node || !IsDevicePathValid(Node,4096))continue;
    for(;!IsDevicePathEnd(Node);Node=NextDevicePathNode(Node)) {
      if(DevicePathType(Node)==4 && DevicePathSubType(Node)==1 &&
         DevicePathNodeLength(Node)==42 && CompareMem(Node,Path,42)==0) {
        if(Match && Match!=Handles[I])Duplicate=TRUE;
        Match=Handles[I];break;
      }
    }
  }
  VOID *Resolved=Match && !Duplicate?FileDevicePath(Match,Name):NULL;
  if(Handles)FreePool(Handles);FreePool(Name);return Resolved;
}
STATIC EFI_STATUS Pad2StartManagedEfi(UINTN Index) {
  UINTN Bytes;CONST UINT8 *Option=Pad2Entry(Index,&Bytes);PAD2_LOAD_OPTION_VIEW V;
  EFI_HANDLE Child=NULL;EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
  if(!Pad2LoadOptionView(Option,Bytes,&V))return EFI_COMPROMISED_DATA;
  VOID *Path=Pad2ManagedDevicePath(Option+V.FilePathOffset,V.FilePathBytes);
  if(!Path)return EFI_OUT_OF_RESOURCES;
  /* Hand the application a blank screen and a console at the top left; the
   * menu is drawn outside SimpleTextOut, so clear both. */
  mPad2MenuDirty=TRUE;
  Pad2Rect((UINT32 *)(UINTN)0xD5100000,0,0,PAD2_UI_WIDTH,PAD2_UI_HEIGHT,0);
  WriteBackDataCacheRange((VOID *)(UINTN)0xD5100000,PAD2_UI_WIDTH*PAD2_UI_HEIGHT*4);
  if(gST->ConOut!=NULL) {
    gST->ConOut->SetAttribute(gST->ConOut,EFI_TEXT_ATTR(EFI_LIGHTGRAY,EFI_BLACK));
    gST->ConOut->ClearScreen(gST->ConOut);
    gST->ConOut->SetCursorPosition(gST->ConOut,0,0);
  }
  EFI_STATUS Status=gBS->LoadImage(FALSE,gImageHandle,Path,NULL,0,&Child);
  FreePool(Path);if(EFI_ERROR(Status))return Status;
  Status=gBS->HandleProtocol(Child,&gEfiLoadedImageProtocolGuid,(VOID **)&Loaded);
  if(!EFI_ERROR(Status)) {
    Loaded->LoadOptionsSize=(UINT32)V.OptionalBytes;
    Loaded->LoadOptions=V.OptionalBytes?(VOID *)(Option+V.OptionalOffset):NULL;
    Status=gBS->StartImage(Child,NULL,NULL);
  }
  gBS->UnloadImage(Child);return Status;
}
#ifdef PAD2_USB_DAILY
STATIC VOID EFIAPI Pad2UsbSpin(EFI_EVENT Event,VOID *Context) {
  (VOID)Event;(VOID)Context;
  if(mPad2Quiet)Pad2ShelfBusy("Looking for removable disks...",++mPad2UsbSpinFrame);
}
/* Every loop pass: run the hot-plug policy (TPL_APPLICATION, real time), serve its
 * scans, retry a slow drive a few times, and keep the menu model (tile count, shelf
 * count, selection) in step with the USB state whether or not a session is up.
 * Returns TRUE while the session is busy (spinner up, buttons ignored). */
/* Set when the selection had to leave the USB tiles (nothing plugged in yet): the first disk
 * to appear takes the selection back, unless a button has been pressed since. */
STATIC BOOLEAN mPad2UsbFocus;
STATIC CONST CHAR8 mPad2UsbPlugHint[]="Plug in a disk",mPad2UsbUnreadable[]="Can't read the USB drive";
STATIC BOOLEAN mPad2UsbMoved; /* this pass moved the selection: a press in progress is void */
#ifdef PAD2_USB_PMIC_EVENTS_RVA
/* Diagnostic build: before an OS starts after a USB session, show the session log until a
 * button is pressed (or 2 minutes pass), so it can be photographed even if the OS fails. */
STATIC VOID Pad2UsbLogShow(CH_KEYS *Keys) {
  if(!mPad2UsbLogCount || !gST->ConOut)return;
  CHAR8 Token[48];CHAR16 Wide[48];UINTN Column=0;
  gST->ConOut->ClearScreen(gST->ConOut);gST->ConOut->SetCursorPosition(gST->ConOut,0,0);
  gST->ConOut->OutputString(gST->ConOut,L"USB session log. Photograph this screen, then press a button.\r\n\r\n");
  UINTN First=mPad2UsbLogCount>PAD2_USB_LOG?mPad2UsbLogCount-PAD2_USB_LOG:0;
  for(UINTN I=First;I<mPad2UsbLogCount;++I){
    UINTN N=Pad2UsbLogToken(I,Token,sizeof(Token));
    if(Column && Column+N+1>90){gST->ConOut->OutputString(gST->ConOut,L"\r\n");Column=0;}
    UnicodeSPrint(Wide,sizeof(Wide),L"%a ",Token);gST->ConOut->OutputString(gST->ConOut,Wide);Column+=N+1;
  }
  gST->ConOut->OutputString(gST->ConOut,L"\r\n");
  /* A press counts only after every button has been seen released for 0.5 s: the press
   * that chose the entry may still be held. 2 minutes by stall count, not the counter. */
  BOOLEAN Down=FALSE;UINTN Released=0;
  for(UINTN Ticks=0;Ticks<12000;++Ticks){
    UINT8 Raw=0;int Valid=ChKeysSample(Keys,&Raw);
    if(Released<50){if(Valid && !Raw)++Released;else Released=0;}
    else if(Valid && Raw)Down=TRUE;
    else if(Valid && Down)break;
    gBS->Stall(10000);
  }
}
/* The same log for Linux, newest entries that fit, on the command line (chboot.usblog=,
 * ignored by the kernel), with the kernel console at loglevel 7 so the panel takeover after a
 * USB session is on screen and in the journal. */
STATIC VOID Pad2UsbLogAppend(CHAR16 **Command,UINTN *CommandBytes) {
  STATIC CONST CHAR8 Fixed[]=" loglevel=7 chboot.usblog=";
  if(!mPad2UsbLogCount)return;
  if(*Command==NULL || *CommandBytes<sizeof(CHAR16) || (*CommandBytes&1) || *CommandBytes>0x10000)
    Pad2Stop(L"USB log command line",EFI_COMPROMISED_DATA);
  UINTN Chars=*CommandBytes/sizeof(CHAR16)-1;
  if((*Command)[Chars]!=0)Pad2Stop(L"USB log command terminator",EFI_COMPROMISED_DATA);
  if(Chars+sizeof(Fixed)+16>2000)return; /* no room: leave Linux's line as it is */
  UINTN Budget=2000-Chars-sizeof(Fixed),Used=0,First=mPad2UsbLogCount;
  UINTN Oldest=mPad2UsbLogCount>PAD2_USB_LOG?mPad2UsbLogCount-PAD2_USB_LOG:0;
  CHAR8 Token[48];
  while(First>Oldest){UINTN N=Pad2UsbLogToken(First-1,Token,sizeof(Token))+1;if(Used+N>Budget)break;Used+=N;--First;}
  CHAR16 *New=AllocateZeroPool((Chars+sizeof(Fixed)+Used+1)*sizeof(CHAR16));
  if(New==NULL)Pad2Stop(L"USB log command line",EFI_OUT_OF_RESOURCES);
  CopyMem(New,*Command,Chars*sizeof(CHAR16));
  UINTN At=Chars;
  for(UINTN I=0;Fixed[I];++I)New[At++]=Fixed[I];
  for(UINTN I=First;I<mPad2UsbLogCount;++I){
    UINTN N=Pad2UsbLogToken(I,Token,sizeof(Token));
    if(I!=First)New[At++]=',';
    for(UINTN J=0;J<N;++J)New[At++]=Token[J];
  }
  New[At++]=0;
  *Command=New;*CommandBytes=At*sizeof(CHAR16);
}
#endif
/* End the USB session behind the screen already drawn: the cleanup steps are progress,
 * not news. A failure still speaks (Pad2Stop and Pad2UsbPowerRequire turn it back on). */
STATIC VOID Pad2UsbEndQuietly(VOID) {
  if(!Pad2UsbSessionUp())return;
  PAD2_USB_LOG_GATE();PAD2_USB_LOG_ADD('e',0);
  BOOLEAN Quiet=mPad2Quiet;mPad2Quiet=TRUE;
  Pad2UsbChildReturned();
  mPad2Quiet=Quiet;
  PAD2_USB_LOG_GATE(); /* notices that arrived during the teardown */
  PAD2_USB_LOG_ADD('E',0); /* teardown returned (a failure would have stopped) */
}
STATIC BOOLEAN Pad2UsbMenuPass(UINTN BootCount,UINTN *Count,PAD2_MENU_STATE *State,INTN *Previous,CONST CHAR8 **UsbNotice) {
#ifdef PAD2_POWER_ACTIONS
  _Static_assert(PAD2_MENU_MAX_ENTRIES==PAD2_STORE_MAX_OPTIONS+PAD2_USB_MAX+PAD2_POWER_ACTION_COUNT,
                 "daily menu capacities must match the input policy");
#endif
  STATIC PAD2_USB_SCAN_RESULT Result;
  STATIC UINT64 RetryAt;STATIC UINTN Retries;STATIC BOOLEAN WasPowered;
  UINT64 Ms=Pad2UsbPlugCounterMs(ChCounter(),ChFrequency());BOOLEAN Busy=FALSE;
  if(Pad2UsbSessionUp()){
    if(mPad2UsbPower.WatchError)
      Pad2Stop(mPad2UsbPower.Powered?L"USB drive power could not be confirmed off. Unplug the drive, then restart"
                                    :L"Removable disks stopped",mPad2UsbPower.WatchError);
    Pad2UsbPlugService(Ms);
    if(mPad2UsbPower.WatchError) /* a fault in this pass: report it before any scan */
      Pad2Stop(mPad2UsbPower.Powered?L"USB drive power could not be confirmed off. Unplug the drive, then restart"
                                    :L"Removable disks stopped",mPad2UsbPower.WatchError);
    if(mPad2UsbPlugRescan){
      Result=Pad2UsbScan();
      if(Result==Pad2UsbScanFailed){
        /* Pad2UsbPlugScanned acknowledges success. Report the failed completion. */
        PAD2_PLUG_EVENT E={0};E.Kind=Pad2PlugScanDone;E.Ok=FALSE;
        mPad2UsbPlugRescan=FALSE;
        Pad2UsbPlugRun(E,Pad2UsbPlugClockMs());
        Pad2UsbPlugCheckFault();
      }else Pad2UsbPlugScanned(mPad2UsbCount,Ms);
    }
    if(mPad2UsbPower.WatchError) /* check again before any input is dispatched */
      Pad2Stop(mPad2UsbPower.Powered?L"USB drive power could not be confirmed off. Unplug the drive, then restart"
                                    :L"Removable disks stopped",mPad2UsbPower.WatchError);
    /* A drive can publish its filesystem after the policy's scan: retry a few times. */
    if(WasPowered!=mPad2UsbPower.Powered){Retries=0;RetryAt=0;WasPowered=mPad2UsbPower.Powered;}
    if(WasPowered&&(!mPad2UsbCount||Result==Pad2UsbScanPartial)&&!Pad2UsbPlugBusy(&mPad2UsbPlug)&&Retries<5){
      if(!RetryAt)RetryAt=Ms+2000;
      else if(Ms>=RetryAt){Result=Pad2UsbScan();++Retries;RetryAt=Ms+2000;}
    }
    Busy=Pad2UsbPlugBusy(&mPad2UsbPlug)?TRUE:FALSE;
  }
  UINTN OldShelf=mPad2ShelfCount,NewShelf=BootCount+Pad2UsbTiles();
  if(NewShelf!=OldShelf){
    UINTN S=State->Selected;BOOLEAN OnUsb=S>=BootCount&&S<OldShelf;
    if(S>=OldShelf)S=S-OldShelf+NewShelf;                 /* a power action: keep it */
    else if(OnUsb){S=NewShelf>BootCount?BootCount:0;       /* a USB tile: first disk, else Android */
      if(NewShelf==BootCount)mPad2UsbFocus=TRUE;}          /* ...and come back when one appears */
    if(mPad2UsbFocus&&OldShelf==BootCount&&NewShelf>BootCount){S=BootCount;mPad2UsbFocus=FALSE;}
    if(S!=State->Selected)mPad2UsbMoved=TRUE;
    State->Selected=(unsigned)S;
    mPad2ShelfCount=NewShelf;*Count=NewShelf
#ifdef PAD2_POWER_ACTIONS
      +PAD2_POWER_ACTION_COUNT
#endif
      ;
    *Previous=-1;mPad2MenuDirty=TRUE;
  }
  /* A powered drive whose filesystems can't be read is not "nothing plugged in". */
  BOOLEAN Unreadable=mPad2UsbPower.Powered&&Result!=Pad2UsbScanClean;
  CONST CHAR8 *Want=Pad2UsbSessionUp()&&!Busy&&!mPad2UsbCount?(Unreadable?mPad2UsbUnreadable:mPad2UsbPlugHint):NULL;
  if(Want!=*UsbNotice){*UsbNotice=Want;*Previous=-1;}
  if(Busy){
    STATIC UINT64 Last;
    if(Ms-Last>=100){Last=Ms;Pad2ShelfBusy("Looking for removable disks...",++mPad2UsbSpinFrame);}
  }
  return Busy;
}
#endif
STATIC INTN Pad2ChooseManaged(BOOLEAN AndroidReady) {
  CH_KEYS Keys={0,0};PAD2_MENU_STATE State={0,0,0,8,0};
  UINTN Count=mPad2Managed?mPad2Entries.Count:2;
#if defined(PAD2_POWER_ACTIONS) || defined(PAD2_USB_MENU)
  UINTN BootCount=Count;
#endif
#ifdef PAD2_USB_MENU
  Pad2UsbScan();Count+=Pad2UsbTiles();
#endif
  mPad2ShelfCount=Count;mPad2ShelfAndroidReady=AndroidReady;
#ifdef PAD2_POWER_ACTIONS
  Count+=PAD2_POWER_ACTION_COUNT;
#endif
  BOOLEAN DefaultNeedsAndroid=!mPad2Managed;
  if(mPad2Managed){UINTN B=0;CONST UINT8 *E=Pad2Entry(0,&B);DefaultNeedsAndroid=(Pad2EntryKind(E,B)==0);}
  unsigned Automatic=((!DefaultNeedsAndroid || AndroidReady) && !mPad2EntryWarning)?1U:0U;
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
  Automatic=0; /* RAM diagnostic only; persistent default is unchanged. */
#endif
  UINTN Target=0;
  if(Pad2BootModeLinuxRestart()) {
    BOOLEAN FoundLinux=FALSE;
    if(!mPad2Managed){Target=1;FoundLinux=TRUE;} /* recovery choices: Android, Linux */
    else {
      for(UINTN I=0;I<mPad2Entries.Count;++I){
        UINTN B=0;CONST UINT8 *E=Pad2Entry(I,&B);
        if(Pad2EntryIsLinuxUki(E,B)){Target=I;FoundLinux=TRUE;break;}
      }
      if(!FoundLinux)for(UINTN I=0;I<mPad2Entries.Count;++I){
        UINTN B=0;CONST UINT8 *E=Pad2Entry(I,&B);
        if(Pad2EntryKind(E,B)==1){Target=I;FoundLinux=TRUE;break;}
      }
    }
    if(FoundLinux){State.Selected=(unsigned)Target;if(!mPad2EntryWarning)Automatic=1U;}
  }
  unsigned Timeout=mPad2Managed && mPad2Entries.Registry.HasTimeout?mPad2Entries.Registry.Timeout:5;
  UINT64 Started=ChCounter(),Frequency=ChFrequency();INTN Previous=-1;int Shown=-2;
  CHAR8 Message[160],Label[64];CONST CHAR8 *Notice=mPad2EntryWarning;
#ifdef PAD2_SHUTDOWN_STATE_AUDIT
  if(!Notice)Notice="Diagnostic menu: automatic boot paused.";
#endif
  if(!ChKeysStart(&Keys))Pad2Stop(L"Menu buttons",EFI_DEVICE_ERROR);
  mPad2BarLit=Automatic?PAD2_SHELF_BAR_W:0;
#ifdef PAD2_USB_DAILY
  CONST CHAR8 *UsbNotice=NULL;BOOLEAN UsbBusy=FALSE,WasBusy=FALSE,WaitRelease=FALSE;
#endif
  for(;;) {
    UINT8 Raw=0;int Valid=ChKeysSample(&Keys,&Raw);
#ifdef PAD2_USB_DAILY
    UsbBusy=Pad2UsbMenuPass(BootCount,&Count,&State,&Previous,&UsbNotice);
    /* No choices while searching, and a button held through the search counts only
     * after it has been released once. */
    /* A press that straddles a USB-driven selection move would start whatever slid
     * under it: drop it, and require a release first. */
    if(mPad2UsbMoved){mPad2UsbMoved=FALSE;State.Armed=0;WaitRelease=TRUE;}
    if(UsbBusy){Raw=0;WaitRelease=TRUE;}
    else if(WaitRelease){if(Valid&&Raw)Raw=0;else WaitRelease=FALSE;}
    unsigned SelBefore=State.Selected;
    if(WasBusy&&!UsbBusy){Previous=-1;mPad2MenuDirty=TRUE;}
    WasBusy=UsbBusy;
    if(UsbNotice&&!Notice)Notice=UsbNotice;
    if(Notice&&Notice!=UsbNotice&&(Notice==mPad2UsbPlugHint||Notice==mPad2UsbUnreadable))Notice=NULL;
#endif
    INTN Result=Pad2MenuTickCount(&State,Raw,Valid,(unsigned)Count);
#ifdef PAD2_USB_DAILY
    if(State.Selected!=SelBefore)mPad2UsbFocus=FALSE; /* the user moved: leave the selection alone */
#endif
    if(Result==-2){
#ifdef PAD2_USB_DAILY
      if(Pad2UsbSessionUp()){
        Pad2UsbPlugSafeOff();
        if(mPad2UsbPower.Powered)Pad2Stop(L"Menu button read. USB drive power could not be confirmed off. Unplug the drive, then restart",EFI_DEVICE_ERROR);
      }
#endif
      Pad2Stop(L"Menu button read",EFI_DEVICE_ERROR);
    }
    int Seconds=Pad2CountdownTickSeconds(&Automatic,Raw,ChCounter()-Started,Frequency,Timeout);
    if((INTN)State.Selected!=Previous || Seconds!=Shown) {
      Previous=State.Selected;Shown=Seconds;
      if(Seconds>0){Pad2EntryLabel(Target,Label);AsciiSPrint(Message,sizeof(Message),"%a starts in %d s",Label,Seconds);}
      mPad2StatusMuted=Seconds>0 || Notice==NULL;
#ifdef PAD2_USB_DAILY
      if(Notice && Notice==UsbNotice)mPad2StatusMuted=TRUE; /* the hint is not an error */
#endif
      Pad2ManagedPaint(State.Selected,Count,Seconds>0?Message:Notice);
      mPad2StatusMuted=TRUE;
    }
    /* The countdown line shrinks smoothly; it goes dark when any key stops the countdown. */
    if(Automatic && Timeout){
      UINT64 E=ChCounter()-Started,T=Frequency*Timeout;
      Pad2ManagedBar(E>=T?0:(UINTN)((T-E)*PAD2_SHELF_BAR_W/T));
    } else Pad2ManagedBar(0);
    if(Seconds==0 && State.Armed)Result=(INTN)Target;
    if(Result>=0) {
#ifdef PAD2_USB_DAILY
      if((UINTN)Result>=BootCount && (UINTN)Result<BootCount+Pad2UsbTiles()){
        Automatic=0;State.Armed=0;Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;
        if(!Pad2UsbSessionUp()){
          EFI_EVENT Spin=NULL;mPad2UsbSpinFrame=0;
          Pad2ShelfBusy("Looking for removable disks...",0);
          if(!EFI_ERROR(gBS->CreateEvent(EVT_TIMER|EVT_NOTIFY_SIGNAL,TPL_CALLBACK,Pad2UsbSpin,NULL,&Spin)))
            gBS->SetTimer(Spin,TimerPeriodic,1000000);
          mPad2Quiet=TRUE;
          EFI_STATUS HostStatus=Pad2UsbHostStart();
          mPad2Quiet=FALSE;
          if(Spin){gBS->SetTimer(Spin,TimerCancel,0);gBS->CloseEvent(Spin);}
          Pad2ShelfBusyClear();
          Notice=NULL;
          if(EFI_ERROR(HostStatus)){AsciiStrCpyS(Message,sizeof(Message),mPad2UsbHostDetail);Notice=Message;}
          /* The loop below follows the session: spinner while busy, tiles per disk. */
        } else {
          CHAR8 Name[64];Pad2EntryLabel((UINTN)Result,Name);
          AsciiSPrint(Message,sizeof(Message),"Starting %a",Name);Pad2ShelfBusy(Message,0);
          PAD2_USB_LOG_ADD('c',1);
          mPad2Quiet=TRUE;mPad2UsbPlugChild=TRUE; /* the timer guards power while it runs */
          EFI_STATUS U=Pad2UsbLaunch((UINTN)Result-BootCount);
          mPad2UsbPlugChild=FALSE;mPad2Quiet=FALSE;
          PAD2_USB_LOG_ADD('C',(UINT32)U);
          if(EFI_ERROR(U)){AsciiSPrint(Message,sizeof(Message),"%a stopped with an error (0x%lx).",Name,(UINT64)U);Notice=Message;}
          else Notice=NULL;
        }
        continue;
      }
#elif defined(PAD2_USB_MENU)
      if((UINTN)Result>=BootCount && (UINTN)Result<=BootCount+mPad2UsbCount+1){
        Automatic=0;
        if((UINTN)Result==BootCount+mPad2UsbCount){
#ifdef PAD2_USB_HOST
          EFI_STATUS HostStatus=Pad2UsbHostStart();
          if(EFI_ERROR(HostStatus)){AsciiSPrint(Message,sizeof(Message),"USB stage %u: %a (0x%lx)",(UINT32)mPad2UsbHostStage,mPad2UsbHostDetail,(UINT64)HostStatus);Notice=Message;Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;State.Armed=0;continue;}
#endif
          Pad2UsbScan();AsciiSPrint(Message,sizeof(Message),"USB scan: %u boot files; status 0x%lx",(UINT32)mPad2UsbCount,(UINT64)mPad2UsbScanStatus);}
        else if((UINTN)Result==BootCount+mPad2UsbCount+1){Pad2UsbAuditMain(gImageHandle,gST);AsciiStrCpyS(Message,sizeof(Message),"USB diagnostics completed");}
        else {EFI_STATUS U=Pad2UsbLaunch((UINTN)Result-BootCount);AsciiSPrint(Message,sizeof(Message),"USB EFI returned: 0x%lx",(UINT64)U);}
        Count=BootCount+mPad2UsbCount+2;mPad2ShelfCount=Count; /* icons follow the rescanned USB entries */
#ifdef PAD2_POWER_ACTIONS
        Count+=PAD2_POWER_ACTION_COUNT;
#endif
        State.Selected=(unsigned)BootCount;Notice=Message;Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;State.Armed=0;continue;
      }
#endif
#ifdef PAD2_POWER_ACTIONS
      if((UINTN)Result>=BootCount
#ifdef PAD2_USB_MENU
         +Pad2UsbTiles()
#endif
       ) {
        Automatic=0;
        if((UINTN)Result-BootCount
#ifdef PAD2_USB_MENU
           -Pad2UsbTiles()
#endif
           ==1){
          Pad2ManagedPaint(State.Selected,Count,"Shutting down...");
#ifdef PAD2_USB_DAILY
          Pad2UsbEndQuietly(); /* USB teardown before the persistent flag, screen kept */
#elif defined(PAD2_USB_FIRMWARE)
          Pad2UsbChildReturned(); /* USB teardown before the persistent flag */
#endif
          EFI_STATUS KpocStatus=Pad2SetKpocFlag();
          if(!EFI_ERROR(KpocStatus)){Pad2RunPowerAction(1);KpocStatus=EFI_DEVICE_ERROR;mPad2KpocStep="power-off returned";}
          AsciiSPrint(Message,sizeof(Message),"Shut down stopped: %a (0x%lx).",
            mPad2KpocStep?mPad2KpocStep:"unknown",(UINT64)KpocStatus);
          Notice=Message;Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;State.Armed=0;Automatic=0;
          continue;
        }
        Pad2ManagedPaint(State.Selected,Count,"Performing device action...");
        /* The action is fixed before it runs: USB cleanup inside it can change the tile count. */
        UINTN Action=(UINTN)Result-BootCount
#ifdef PAD2_USB_MENU
          -Pad2UsbTiles()
#endif
          ;
#ifdef PAD2_USB_DAILY
        Pad2UsbEndQuietly(); /* after the action is fixed; its own teardown then has nothing to print */
#endif
        EFI_STATUS Status=Pad2RunPowerAction(Action);
        if(Action==2)
          AsciiSPrint(Message,sizeof(Message),"Fastboot stopped at %a (0x%lx). Nothing was changed.",
            mPad2ReasonStep?mPad2ReasonStep:"start",(UINT64)Status);
        else AsciiSPrint(Message,sizeof(Message),"%a didn't work (0x%lx).",Pad2PowerLabel(Action),(UINT64)Status);
        Notice=Message;Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;State.Armed=0;
        continue;
      }
#endif
      UINTN Bytes=0;CONST UINT8 *Entry=mPad2Managed?Pad2Entry((UINTN)Result,&Bytes):NULL;
      INTN Kind=Entry?Pad2EntryKind(Entry,Bytes):Result;
#ifdef PAD2_USB_DAILY
      /* Android/Linux don't need USB from us: end the session now (full cleanup, drive
       * power off), so a failure before their exit can't leave the port powered. */
      if((Kind==1 || (Kind==0 && AndroidReady)) && Pad2UsbSessionUp()){
        /* The OS's own "Starting" screen, up now rather than after the cleanup. */
        CHAR8 Name[64];Pad2EntryLabel((UINTN)Result,Name);mPad2StartKind=Pad2ShelfKind((UINTN)Result);
        AsciiSPrint(Message,sizeof(Message),"Starting %a",Name);Pad2ShelfStarting(Message);
        Pad2UsbEndQuietly();
#ifdef PAD2_USB_PMIC_EVENTS_RVA
        Pad2UsbLogShow(&Keys);Pad2ShelfStarting(Message);
#endif
      }
#endif
      if(Kind==0 || Kind==1){Pad2EntryLabel((UINTN)Result,mPad2StartLabel);mPad2StartKind=Pad2ShelfKind((UINTN)Result);}
      if(Kind==0 && AndroidReady)return 1; /* Existing native dispatch. */
      if(Kind==1)return 0; /* Existing external-Linux dispatch. */
      Automatic=0;
      if(Kind==0)Notice=mPad2AndroidNotice;
      else {
#ifdef PAD2_USB_DAILY
        /* Saved EFI applications run from the internal disk: end USB first so the port is
         * never powered without a monitor (only USB tiles keep the session). */
        if(Pad2UsbSessionUp()){
          CHAR8 Name[64];Pad2EntryLabel((UINTN)Result,Name);
          AsciiSPrint(Message,sizeof(Message),"Starting %a",Name);Pad2ShelfBusy(Message,0);
          Pad2UsbEndQuietly();
        }
#endif
        EFI_STATUS Status=Pad2StartManagedEfi((UINTN)Result);
        if(EFI_ERROR(Status)){AsciiSPrint(Message,sizeof(Message),"The application stopped with an error (0x%lx).",(UINT64)Status);Notice=Message;}
        else Notice=NULL;
      }
      Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;State.Armed=0;
    }
    gBS->Stall(10000);
  }
}
