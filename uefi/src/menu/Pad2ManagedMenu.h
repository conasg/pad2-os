/* SPDX-License-Identifier: GPL-2.0-only */
/* Read-only ESP boot registry & Shelf menu UI. No SetVariable or firmware storage writes. */
#include "Pad2BootImport.h"
#include "Pad2PowerActions.h"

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
  UINTN BootCount=mPad2Managed?mPad2Entries.Count:2;
  if(Index>=BootCount){AsciiStrCpyS(Label,64,Pad2PowerLabel(Index-BootCount));return;}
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
 * reading it stalls button polling for seconds. */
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
/* ---- Shelf layout ----
 * Boot entries as large icons in a row (four per page), the name under each, a thin
 * countdown line and one status line; Reboot, Shut down and Fastboot as small icons with
 * text along the bottom. Panel coordinates; text Y is the baseline. */
#include "Pad2ShelfIcons.h"
#define PAD2_SHELF_PER_PAGE 4
#define PAD2_SHELF_BAR_X 1320
#define PAD2_SHELF_BAR_Y 1500
#define PAD2_SHELF_BAR_W 360
#define PAD2_SHELF_BAR_H 6
enum { Pad2KindAndroid, Pad2KindLinux, Pad2KindEfi, Pad2KindReboot, Pad2KindPower, Pad2KindFastboot };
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
  if(!mPad2Managed)return I==0?Pad2KindAndroid:Pad2KindLinux;
  if(I<mPad2Entries.Count){UINTN B=0;CONST UINT8 *E=Pad2Entry(I,&B);INTN K=Pad2EntryKind(E,B);
    return K==0?Pad2KindAndroid:(K==1 || Pad2EntryIsLinuxUki(E,B))?Pad2KindLinux:Pad2KindEfi;}
  return Pad2KindEfi;
}
STATIC CONST UINT8 *Pad2ShelfIcon(UINTN Kind,UINTN *Size) {
  switch(Kind){
  case Pad2KindAndroid: *Size=PAD2_ICON_ANDROID_SIZE;return mPad2IconAndroid;
  case Pad2KindLinux: *Size=PAD2_ICON_LINUX_SIZE;return mPad2IconLinux;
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
STATIC VOID Pad2ShelfCentred(UINT32 *Fb,CONST CHBOOT_FONT *F,CONST CHAR8 *S,INTN Cx,INTN Base,INTN MaxW,UINT32 Fg) {
  CHAR8 T[PAD2_SHELF_FIT];Pad2ShelfFit(T,F,S,MaxW);
  Pad2Text(Fb,F,T,(int)(Cx-Pad2ShelfWidth(F,T)/2),(int)Base,Fg,mPad2ShelfBg);
}
#define PAD2_SHELF_NOTICE_BASE 1630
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
  return (mPad2MenuBack && mPad2MenuFront)?mPad2MenuBack:Live;
}
STATIC VOID Pad2ManagedPaint(UINTN Selected,UINTN Count,CONST CHAR8 *Message) {
  UINT32 *Live=(UINT32 *)(UINTN)0xD5100000,*Fb=Pad2ManagedTarget(Live);
  Pad2ShelfDraw(Fb,Selected,Count,Message);
  if(Fb!=Live)Pad2ManagedPresent(Live,Fb,mPad2MenuFront);
  else WriteBackDataCacheRange(Fb,3000*2120*4);
}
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
STATIC VOID Pad2ShelfStarting(CONST CHAR8 *Text) {
  UINT32 *Fb=(UINT32 *)(UINTN)0xD5100000;
  Pad2Rect(Fb,0,0,PAD2_UI_WIDTH,PAD2_UI_HEIGHT,mPad2ShelfBg);
  Pad2ShelfMask(Fb,mPad2StartKind,1300,640,400,mPad2ShelfOn);
  Pad2ShelfCentred(Fb,&FontTITLE,Text,1500,1240,2800,0xF2F5F7);
  WriteBackDataCacheRange(Fb,PAD2_UI_WIDTH*PAD2_UI_HEIGHT*4);
  mPad2MenuDirty=TRUE;
}
/* Resolve the standard HD()+File() short form against discovered filesystem handles. */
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
  BOOLEAN IsUki=Pad2EntryIsLinuxUki(Option,Bytes);
  mPad2MenuDirty=TRUE;
  if(!IsUki) {
    Pad2Rect((UINT32 *)(UINTN)0xD5100000,0,0,PAD2_UI_WIDTH,PAD2_UI_HEIGHT,0);
    WriteBackDataCacheRange((VOID *)(UINTN)0xD5100000,PAD2_UI_WIDTH*PAD2_UI_HEIGHT*4);
    if(gST->ConOut!=NULL) {
      gST->ConOut->SetAttribute(gST->ConOut,EFI_TEXT_ATTR(EFI_LIGHTGRAY,EFI_BLACK));
      gST->ConOut->ClearScreen(gST->ConOut);
      gST->ConOut->SetCursorPosition(gST->ConOut,0,0);
    }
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
STATIC INTN Pad2ChooseManaged(BOOLEAN AndroidReady) {
  CH_KEYS Keys={0,0};PAD2_MENU_STATE State={0,0,0,8,0};
  UINTN BootCount=mPad2Managed?mPad2Entries.Count:2;
  UINTN Count=BootCount+PAD2_POWER_ACTION_COUNT;
  mPad2ShelfCount=BootCount;mPad2ShelfAndroidReady=AndroidReady;

  BOOLEAN DefaultNeedsAndroid=!mPad2Managed;
  if(mPad2Managed){UINTN B=0;CONST UINT8 *E=Pad2Entry(0,&B);DefaultNeedsAndroid=(Pad2EntryKind(E,B)==0);}
  unsigned Automatic=((!DefaultNeedsAndroid || AndroidReady) && !mPad2EntryWarning)?1U:0U;
  UINTN Target=0;
  if(Pad2BootModeLinuxRestart()) {
    BOOLEAN FoundLinux=FALSE;
    if(!mPad2Managed){Target=1;FoundLinux=TRUE;}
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
  if(!ChKeysStart(&Keys))Pad2Stop(L"Menu buttons",EFI_DEVICE_ERROR);
  mPad2BarLit=Automatic?PAD2_SHELF_BAR_W:0;

  for(;;) {
    UINT8 Raw=0;int Valid=ChKeysSample(&Keys,&Raw);
    INTN Result=Pad2MenuTickCount(&State,Raw,Valid,(unsigned)Count);
    if(Result==-2)Pad2Stop(L"Menu button read",EFI_DEVICE_ERROR);
    int Seconds=Pad2CountdownTickSeconds(&Automatic,Raw,ChCounter()-Started,Frequency,Timeout);
    if((INTN)State.Selected!=Previous || Seconds!=Shown) {
      Previous=State.Selected;Shown=Seconds;
      if(Seconds>0){Pad2EntryLabel(Target,Label);AsciiSPrint(Message,sizeof(Message),"%a starts in %d s",Label,Seconds);}
      mPad2StatusMuted=Seconds>0 || Notice==NULL;
      Pad2ManagedPaint(State.Selected,Count,Seconds>0?Message:Notice);
      mPad2StatusMuted=TRUE;
    }
    if(Automatic && Timeout){
      UINT64 E=ChCounter()-Started,T=Frequency*Timeout;
      Pad2ManagedBar(E>=T?0:(UINTN)((T-E)*PAD2_SHELF_BAR_W/T));
    } else Pad2ManagedBar(0);
    if(Seconds==0 && State.Armed)Result=(INTN)Target;
    if(Result>=0) {
      if((UINTN)Result>=BootCount) {
        UINTN Action=(UINTN)Result-BootCount;
        Automatic=0;
        if(Action==1){
          Pad2ManagedPaint(State.Selected,Count,"Shutting down...");
          EFI_STATUS KpocStatus=Pad2SetKpocFlag();
          if(!EFI_ERROR(KpocStatus)){Pad2RunPowerAction(1);KpocStatus=EFI_DEVICE_ERROR;mPad2KpocStep="power-off returned";}
          AsciiSPrint(Message,sizeof(Message),"Shut down stopped: %a (0x%lx).",
            mPad2KpocStep?mPad2KpocStep:"unknown",(UINT64)KpocStatus);
          Notice=Message;Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;State.Armed=0;
          continue;
        }
        Pad2ManagedPaint(State.Selected,Count,"Performing device action...");
        EFI_STATUS Status=Pad2RunPowerAction(Action);
        if(Action==2)
          AsciiSPrint(Message,sizeof(Message),"Fastboot stopped at %a (0x%lx). Nothing was changed.",
            mPad2ReasonStep?mPad2ReasonStep:"start",(UINT64)Status);
        else AsciiSPrint(Message,sizeof(Message),"%a didn't work (0x%lx).",Pad2PowerLabel(Action),(UINT64)Status);
        Notice=Message;Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;State.Armed=0;
        continue;
      }
      UINTN Bytes=0;CONST UINT8 *Entry=mPad2Managed?Pad2Entry((UINTN)Result,&Bytes):NULL;
      INTN Kind=Entry?Pad2EntryKind(Entry,Bytes):Result;
      if(Kind==0 || Kind==1){Pad2EntryLabel((UINTN)Result,mPad2StartLabel);mPad2StartKind=Pad2ShelfKind((UINTN)Result);}
      if(Kind==0 && AndroidReady)return 1;
      if(Kind==1)return 0;
      Automatic=0;
      if(Kind==0)Notice=mPad2AndroidNotice;
      else {
        CHAR8 Name[64];Pad2EntryLabel((UINTN)Result,Name);
        mPad2StartKind=Pad2ShelfKind((UINTN)Result);
        AsciiSPrint(Message,sizeof(Message),"Starting %a",Name);
        Pad2ShelfStarting(Message);
        EFI_STATUS Status=Pad2StartManagedEfi((UINTN)Result);
        if(EFI_ERROR(Status)){AsciiSPrint(Message,sizeof(Message),"The application stopped with an error (0x%lx).",(UINT64)Status);Notice=Message;}
        else Notice=NULL;
      }
      Previous=-1;Shown=-2;mPad2MenuDirty=TRUE;State.Armed=0;
    }
    gBS->Stall(10000);
  }
}
