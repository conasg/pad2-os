/* VM-only protocol contract. No tablet hardware access or deployment code. */
#include <Uefi.h>
#include <Protocol/DevicePath.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/LoadFile2.h>
#include <Guid/Fdt.h>
#define VM_CONTEXT_GUID {0x140d65b0,0xdbd5,0x4382,{0xb7,0xd3,0x13,0xc4,0xc8,0x04,0x48,0x03}}
typedef struct {
 UINT64 Magic;
 UINTN Scenario,ChildSeen,FdtMatched,InitrdMatched,CommandMatched,CleanupCount,InstallFailures,FixupCalls;
 CONST UINT8 *ExpectedFdt;
 UINTN ExpectedFdtBytes;
} VM_CONTEXT;
/* Exact ABI from reviewed systemd 257.13 proto/dt-fixup.h. */
typedef struct VM_DT_FIXUP VM_DT_FIXUP;
struct VM_DT_FIXUP {UINT64 Revision;EFI_STATUS (EFIAPI *Fixup)(VM_DT_FIXUP *,VOID *,UINTN *,UINT32);};
#define VM_DT_FIXUP_GUID {0xe617d64c,0xfe08,0x46da,{0xf4,0xdc,0xbb,0xd5,0x87,0x0c,0x73,0x00}}
static VOID VmUart(CONST CHAR8 *s){volatile UINT32 *dr=(VOID *)0x09000000,*fr=(VOID *)0x09000018;while(*s){while(*fr&(1u<<5)){}*dr=(UINT8)*s++;}}
static VOID VmExit(UINT64 status){UINT64 block[]={0x20026,status};register UINT64 x0 __asm__("x0")=0x20;register VOID *x1 __asm__("x1")=block;__asm__ volatile("hlt #0xf000" : "+r"(x0) : "r"(x1) : "memory");for(;;);}
static BOOLEAN VmEqual(CONST VOID *a,CONST VOID *b,UINTN n){CONST UINT8 *x=a,*y=b;while(n--)if(*x++!=*y++)return FALSE;return TRUE;}
static VOID *VmFdt(EFI_SYSTEM_TABLE *s){EFI_GUID g=FDT_TABLE_GUID;for(UINTN i=0;i<s->NumberOfTableEntries;i++)if(VmEqual(&g,&s->ConfigurationTable[i].VendorGuid,sizeof(g)))return s->ConfigurationTable[i].VendorTable;return NULL;}
static CONST CHAR16 VmCommand[]=L"pad2.vm=protocol-fixture quiet";
static EFI_GUID VmInitrdGuid={0x5568e427,0x68fc,0x4f3d,{0xac,0x74,0xca,0x55,0x52,0x31,0xcc,0x68}};
static EFI_GUID VmLoadFileGuid=EFI_LOAD_FILE2_PROTOCOL_GUID;
static struct {VENDOR_DEVICE_PATH Vendor;EFI_DEVICE_PATH_PROTOCOL End;} __attribute__((packed)) VmInitrdPath={
 {{MEDIA_DEVICE_PATH,MEDIA_VENDOR_DP,{20,0}},{0x5568e427,0x68fc,0x4f3d,{0xac,0x74,0xca,0x55,0x52,0x31,0xcc,0x68}}},
 {END_DEVICE_PATH_TYPE,END_ENTIRE_DEVICE_PATH_SUBTYPE,{4,0}}};
