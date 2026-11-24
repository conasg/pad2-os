/* Read-only EFI application: no ConnectController, SetVariable, reset or writes.
 * Reports existing host/USB/block/filesystem state and validates fallback PE.
 * Run after internal storage initialization; return to menu after observation. */
#include <Uefi.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/DevicePath.h>
#include <Protocol/BlockIo.h>
#include <Protocol/UsbIo.h>
#include <Protocol/Usb2HostController.h>
#include "Pad2UsbPath.h"
#ifdef PAD2_USB_FIRMWARE
static VOID Pad2UsbExtraDiagnostics(EFI_SYSTEM_TABLE *System);
#endif
static EFI_BOOT_SERVICES *B;static EFI_SYSTEM_TABLE *T;
static void say(CHAR16 *s){T->ConOut->OutputString(T->ConOut,s);}
static void hex(UINT64 v){CHAR16 s[19];s[0]='0';s[1]='x';for(unsigned i=0;i<16;i++){unsigned d=(v>>((15-i)*4))&15;s[i+2]=(CHAR16)(d<10?'0'+d:'A'+d-10);}s[18]=0;say(s);}
static void line(CHAR16 *s,UINT64 v){say(s);hex(v);say(L"\r\n");}
static UINTN count(EFI_GUID *g,CHAR16 *s){UINTN n=0;EFI_HANDLE *h=NULL;EFI_STATUS r=B->LocateHandleBuffer(ByProtocol,g,NULL,&n,&h);say(s);if(r==EFI_NOT_FOUND){say(L"none\r\n");return 0;}line(L"status ",r);if(!EFI_ERROR(r))line(L"count ",n);if(h)B->FreePool(h);return EFI_ERROR(r)?0:n;}
static int usb(EFI_HANDLE h){EFI_GUID g=EFI_DEVICE_PATH_PROTOCOL_GUID;UINT8 *p=NULL;if(EFI_ERROR(B->HandleProtocol(h,&g,(VOID **)&p))||!p)return -1;
 /* UEFI-owned protocol is trusted allocated memory; cap total walk4096. */
 unsigned at=0;while(at<4096){if(4096-at<4)return -1;unsigned n=p[at+2]|((unsigned)p[at+3]<<8);if(n<4||n>4096-at)return -1;if(p[at]==0x7f&&p[at+1]==0xff)return Pad2UsbPath(p,at+n);at+=n;}return -1;}
static EFI_STATUS fallback(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs){EFI_FILE_PROTOCOL *r=NULL,*f=NULL;EFI_STATUS s=fs->OpenVolume(fs,&r);if(EFI_ERROR(s))return s;
 s=r->Open(r,&f,L"\\EFI\\BOOT\\BOOTAA64.EFI",EFI_FILE_MODE_READ,0);if(!EFI_ERROR(s)){UINT8 d[64];UINTN n=sizeof(d);s=f->Read(f,&n,d);
 if(!EFI_ERROR(s)){if(n!=64||d[0]!='M'||d[1]!='Z')s=EFI_LOAD_ERROR;else{UINT32 off=(UINT32)d[60]|((UINT32)d[61]<<8)|((UINT32)d[62]<<16)|((UINT32)d[63]<<24);
 if(off<64||off>0x100000)s=EFI_LOAD_ERROR;else{s=f->SetPosition(f,off);if(!EFI_ERROR(s)){n=26;s=f->Read(f,&n,d);if(!EFI_ERROR(s)&&(n!=26||d[0]!='P'||d[1]!='E'||d[2]||d[3]||d[4]!=0x64||d[5]!=0xaa||d[24]!=0x0b||d[25]!=2))s=EFI_UNSUPPORTED;}}}}
 EFI_STATUS c=f->Close(f);if(!EFI_ERROR(s))s=c;}
 EFI_STATUS c=r->Close(r);return EFI_ERROR(s)?s:c;
}
EFI_STATUS EFIAPI EfiMain(EFI_HANDLE image,EFI_SYSTEM_TABLE *system){(void)image;T=system;B=T->BootServices;T->ConOut->ClearScreen(T->ConOut);T->ConOut->SetCursorPosition(T->ConOut,0,0);
 say(L"USB BOOT DIAGNOSTICS - READ ONLY\r\nValues are hexadecimal. No controller is started by this app.\r\n");
 EFI_GUID host=EFI_USB2_HC_PROTOCOL_GUID,io=EFI_USB_IO_PROTOCOL_GUID,block=EFI_BLOCK_IO_PROTOCOL_GUID,fs=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
 EFI_GUID config={0xe722b03f,0xb250,0x42ce,{0x8e,0xbd,0x5b,0xd5,0x18,0x12,0xd0,0x37}},
 iommu={0x54b6d3b4,0x5d33,0x4f91,{0x86,0x00,0x6c,0x41,0xd5,0xde,0xb1,0x9a}};
 count(&config,L"Native USB config interfaces: ");count(&iommu,L"Native IOMMU providers: ");
 count(&host,L"USB host controllers: ");count(&io,L"USB interfaces: ");count(&block,L"All block devices: ");
 UINTN n=0,usbCount=0;EFI_HANDLE *h=NULL;EFI_STATUS s=B->LocateHandleBuffer(ByProtocol,&fs,NULL,&n,&h);line(L"Filesystem enumeration status ",s);
 if(!EFI_ERROR(s))for(UINTN i=0;i<n;i++){int k=usb(h[i]);if(k<0){line(L"Invalid/missing filesystem path at index ",i);continue;}if(!k)continue;usbCount++;line(L"USB filesystem index ",i);EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *f=NULL;s=B->HandleProtocol(h[i],&fs,(VOID **)&f);if(!EFI_ERROR(s)&&f)s=fallback(f);else if(!EFI_ERROR(s))s=EFI_DEVICE_ERROR;line(L"BOOTAA64.EFI ARM64 PE check ",s);}
 if(h)B->FreePool(h);line(L"USB filesystem count ",usbCount);say(L"Zero status means ARM64 PE header found; it does not prove bootability.\r\n");
#ifdef PAD2_USB_FIRMWARE
 say(L"Controller and port details in ten seconds.\r\n");B->Stall(10000000);
 Pad2UsbExtraDiagnostics(system);
#endif
#ifdef PAD2_USB_MENU_AUDIT
 say(L"Returning to the menu in fifteen seconds.\r\n");
#else
 say(L"Press a key to return. No keys? Physical reset returns to installed boot.\r\n");
#endif
#ifdef PAD2_USB_MENU_AUDIT
 B->Stall(15000000);return EFI_SUCCESS;
#else
 if(T->ConIn&&T->ConIn->WaitForKey){UINTN index;B->WaitForEvent(1,&T->ConIn->WaitForKey,&index);EFI_INPUT_KEY key;T->ConIn->ReadKeyStroke(T->ConIn,&key);}return EFI_SUCCESS;
#endif
}
