#include <Uefi.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleFileSystem.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
static void FreePool(void *p){free(p);}
#define CopyMem(D,S,N) memcpy((D),(S),(N))
static EFI_BOOT_SERVICES Boot,*gBS=&Boot;static EFI_HANDLE gImageHandle=(VOID *)99;
static unsigned Mode,Opens,Starts,Loads,Unloads;static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL Fs;static EFI_FILE_PROTOCOL Root,File;
static UINT8 Path[]={3,5,6,0,0,0,0x7f,0xff,4,0};
static EFI_DEVICE_PATH_PROTOCOL *DevicePathFromHandle(EFI_HANDLE H){(void)H;return (VOID *)Path;}
static BOOLEAN IsDevicePathValid(CONST EFI_DEVICE_PATH_PROTOCOL *P,UINTN N){(void)P;(void)N;return Mode!=1;}
static UINTN GetDevicePathSize(CONST EFI_DEVICE_PATH_PROTOCOL *P){(void)P;return sizeof(Path);}
static EFI_DEVICE_PATH_PROTOCOL *FileDevicePath(EFI_HANDLE H,CONST CHAR16 *N){(void)H;assert(N[0]=='\\');return Mode==5?NULL:malloc(64);}
#include "Pad2UsbMenu.h"
enum { NoFilesystems=10, MixedFilesystems, LocateFailed };
static EFI_STATUS EFIAPI handles(EFI_LOCATE_SEARCH_TYPE S,EFI_GUID *G,VOID *K,UINTN *N,EFI_HANDLE **H){(void)S;(void)G;(void)K;
 if(Mode==NoFilesystems)return EFI_NOT_FOUND;
 if(Mode==LocateFailed)return EFI_DEVICE_ERROR;
 *N=Mode==6?9:Mode==MixedFilesystems?2:1;*H=malloc(*N*sizeof(**H));for(UINTN I=0;I<*N;I++)(*H)[I]=(VOID *)(I+1);return EFI_SUCCESS;}
static EFI_LOADED_IMAGE_PROTOCOL ChildImage;
static EFI_STATUS EFIAPI protocol(EFI_HANDLE H,EFI_GUID *G,VOID **P){if(Mode==MixedFilesystems&&H==(VOID *)1)return EFI_NOT_FOUND;
 EFI_GUID LoadedGuid=EFI_LOADED_IMAGE_PROTOCOL_GUID;
 if(G->Data1==LoadedGuid.Data1){ChildImage.ImageBase=(VOID *)0x100000;ChildImage.ImageCodeType=Mode==9?EfiBootServicesCode:EfiLoaderCode;*P=&ChildImage;}else *P=&Fs;return EFI_SUCCESS;}
static EFI_STATUS EFIAPI volume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *F,EFI_FILE_PROTOCOL **R){assert(F==&Fs);*R=&Root;return Mode==2?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI open(EFI_FILE_PROTOCOL *R,EFI_FILE_PROTOCOL **F,CHAR16 *N,UINT64 M,UINT64 A){assert(R==&Root&&N[0]=='\\'&&M==EFI_FILE_MODE_READ&&!A);Opens++;*F=&File;return Mode==3?EFI_NOT_FOUND:EFI_SUCCESS;}
/* Volume label "EFI BOOT  " (trailing blanks trimmed); Mode 3 also reports no label. */
static EFI_STATUS EFIAPI info(EFI_FILE_PROTOCOL *F,EFI_GUID *G,UINTN *N,VOID *B){(void)G;assert(F==&Root);
 static const CHAR16 L[]=u"EFI BOOT  ";if(Mode==3)return EFI_UNSUPPORTED;if(*N<sizeof(L))return EFI_BUFFER_TOO_SMALL;memcpy(B,L,sizeof(L));*N=sizeof(L);return EFI_SUCCESS;}
static EFI_STATUS EFIAPI close(EFI_FILE_PROTOCOL *F){(void)F;return Mode==4?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI load(BOOLEAN B,EFI_HANDLE P,EFI_DEVICE_PATH_PROTOCOL *D,VOID *S,UINTN N,EFI_HANDLE *H){assert(!B&&P==gImageHandle&&D&&!S&&!N);Loads++;*H=(VOID *)55;return Mode==7?EFI_LOAD_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI start(EFI_HANDLE H,UINTN *N,CHAR16 **E){assert(H==(VOID *)55&&!N&&!E);Starts++;return Mode==8?EFI_ABORTED:EFI_SUCCESS;}
static EFI_STATUS EFIAPI unload(EFI_HANDLE H){assert(H==(VOID *)55);Unloads++;return Mode==9?EFI_DEVICE_ERROR:EFI_SUCCESS;}
int main(void){Boot.LocateHandleBuffer=handles;Boot.HandleProtocol=protocol;Boot.LoadImage=load;Boot.StartImage=start;Boot.UnloadImage=unload;Fs.OpenVolume=volume;Root.Open=open;Root.GetInfo=info;Root.Close=File.Close=close;
 for(Mode=0;Mode<10;Mode++){Opens=Loads=Starts=Unloads=0;PAD2_USB_SCAN_RESULT result=Pad2UsbScan();
  if(Mode>=1&&Mode<=5){assert(!mPad2UsbCount);assert(result==(Mode==1||Mode==3?Pad2UsbScanClean:Pad2UsbScanPartial));continue;}
  assert(mPad2UsbCount==(Mode==6?8:1));if(Mode==6){assert(result==Pad2UsbScanPartial);assert(mPad2UsbScanStatus==EFI_OUT_OF_RESOURCES);continue;}
  assert(result==Pad2UsbScanClean);
  assert(!strcmp(mPad2UsbNames[0],"EFI BOOT"));
  EFI_STATUS S=Pad2UsbLaunch(0);assert((S==EFI_SUCCESS)==(Mode==0));assert(Loads==1);assert(Starts==(Mode==7||Mode==9?0:1));assert(Unloads==(Mode==8||Mode==9?1:0));
 }
 Mode=NoFilesystems;assert(Pad2UsbScan()==Pad2UsbScanClean);assert(!mPad2UsbCount&&mPad2UsbScanStatus==EFI_SUCCESS);
 Mode=MixedFilesystems;assert(Pad2UsbScan()==Pad2UsbScanPartial);assert(mPad2UsbCount==1&&mPad2UsbScanStatus==EFI_NOT_FOUND);
 assert(Pad2UsbLaunch(0)==EFI_SUCCESS);
 Mode=LocateFailed;assert(Pad2UsbScan()==Pad2UsbScanFailed);assert(!mPad2UsbCount&&mPad2UsbScanStatus==EFI_DEVICE_ERROR);assert(Pad2UsbLaunch(0)==EFI_INVALID_PARAMETER);
 puts("PASS: USB scan/re-scan/path cap, missing file, I/O, memory, loader/start/unload failures; no storage writes");return 0;}
