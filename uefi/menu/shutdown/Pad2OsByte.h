/* Unit-specific terminal probe. Never unpatch the global PMIC write shim.
 * All offsets are pinned to the selected, offline-verified native images. */
#include "Pad2OsBytePolicy.h"
typedef struct {UINT64 *Sdam,*Charger,*Spmi;UINT8 *P,*T;UINT32 Slave,Address;} PAD2_OS_BYTE;
#include "Pad2OsMemory.h"
STATIC EFI_STATUS Pad2OsReject(CHAR16 *Check,EFI_STATUS S) {
 CHAR16 Text[192];UnicodeSPrint(Text,sizeof(Text),L"OS-byte guard: %s; %r\r\n",Check,S);Pad2Message(Text);return S;
}
STATIC UINT64 Pad2OsQ(CONST VOID *P){UINT64 V;CopyMem(&V,P,8);return V;}
STATIC UINT32 Pad2OsD(CONST VOID *P){UINT32 V;CopyMem(&V,P,4);return V;}
STATIC UINT16 Pad2OsW(CONST VOID *P){UINT16 V;CopyMem(&V,P,2);return V;}
STATIC EFI_STATUS Pad2OsResolve(VOID *Context) {
 PAD2_OS_BYTE *C=Context;EFI_GUID Guid={0xfa5f306b,0xf47d,0x4ac4,{0xa4,0x7d,0x88,0x2f,0x82,0x04,0xec,0x30}};
 EFI_STATUS S=gBS->LocateProtocol(&Guid,NULL,(VOID **)&C->Spmi);
 if(S!=EFI_SUCCESS||!C->Spmi)return Pad2OsReject(L"SPMI protocol",EFI_UNSUPPORTED);
 EFI_HANDLE *H=NULL;UINTN N=0;
 S=gBS->LocateHandleBuffer(ByProtocol,&gEfiLoadedImageProtocolGuid,NULL,&N,&H);
 if(S!=EFI_SUCCESS)return Pad2OsReject(L"Loaded image enumeration",S);
 for(UINTN I=0;I<N;++I){EFI_LOADED_IMAGE_PROTOCOL *L=NULL;
  if(gBS->HandleProtocol(H[I],&gEfiLoadedImageProtocolGuid,(VOID **)&L)!=EFI_SUCCESS||!L)continue;
  UINT64 B=(UINTN)L->ImageBase;
  if(L->ImageSize>=0x3ea38 && C->Charger[56]==B+0x28228 && C->Sdam[1]==B+0x3610)C->P=L->ImageBase;
  if(L->ImageSize>=0x9278 && (UINTN)C->Spmi==B+0x7098 && C->Spmi[0]==0x10003 &&
     C->Spmi[1]==B+0x13ec && C->Spmi[2]==B+0x14ac)C->T=L->ImageBase;
 }
 FreePool(H);
 if(!C->P||!C->T)return Pad2OsReject(L"Native image identities",EFI_UNSUPPORTED);
 CONST UINT8 Stub[]={0xe0,0x03,0x1f,0x2a,0xc0,0x03,0x5f,0xd6};
 if(CompareMem(C->P+0x22d84,Stub,8)||CompareMem(C->T+0x154c,Stub,8))return Pad2OsReject(L"Native write restrictions",EFI_UNSUPPORTED);
 /* Require normal SPMI route and the exact same protocol used by native SDAM. */
 if(C->P[0x3d9dd]!=1||C->P[0x3d9dc]!=0||!C->T[0x72e8]||
    Pad2OsQ(C->P+0x3ea30)!=(UINTN)C->Spmi)return Pad2OsReject(L"Normal SPMI transport identity",EFI_UNSUPPORTED);
 UINT8 *D=(VOID *)(UINTN)Pad2OsQ(C->P+0x3e248);
 S=Pad2OsRange(D,56,8,FALSE);if(S!=EFI_SUCCESS)return Pad2OsReject(L"SDAM descriptor memory",S);
 UINT8 *Comm=(VOID *)(UINTN)Pad2OsQ(D),*Layout=(VOID *)(UINTN)Pad2OsQ(D+8);
 UINT32 *Caps=(VOID *)(UINTN)Pad2OsQ(D+24);
 if(Layout!=C->P+0x37e5c||Pad2OsW(Layout)!=0x100||Pad2OsW(Layout+2)!=0x40)
  return Pad2OsReject(L"SDAM layout identity",EFI_COMPROMISED_DATA);
 if(D[16]<=15||D[16]>72)return Pad2OsReject(L"SDAM peripheral count",EFI_COMPROMISED_DATA);
 S=Pad2OsRange(Comm,16,4,FALSE);if(S!=EFI_SUCCESS)return Pad2OsReject(L"PMIC communication descriptor memory",S);
 S=Pad2OsRange(Caps,(UINTN)D[16]*sizeof(*Caps),4,FALSE);if(S!=EFI_SUCCESS)return Pad2OsReject(L"SDAM capacity array memory",S);
 if(Caps[15]<31)return Pad2OsReject(L"SDAM byte capacity",EFI_COMPROMISED_DATA);
 C->Slave=Pad2OsD(Comm);C->Address=(UINT32)Pad2OsW(D+32)+15*0x100+0x40+30;
 if(C->Slave>15||C->Address>0xffff)return Pad2OsReject(L"PMIC slave/register bounds",EFI_COMPROMISED_DATA);
 /* Reject the native dynamic remapping/retry path, not merely app-level retries.
  * SPMI27e0 selects config[3]+72*bus; bus is fixed to zero here. */
 UINT8 *Config=(VOID *)(UINTN)Pad2OsQ(C->T+0x7658);
 /* Native3b28 copies static7210 ->7658; relocation targets71f0/7160. */
 if(Config!=C->T+0x71f0||Pad2OsQ(C->T+0x7210)!=(UINTN)Config)
  return Pad2OsReject(L"SPMI configuration identity",EFI_COMPROMISED_DATA);
 S=Pad2OsRange(Config,32,8,TRUE);if(S!=EFI_SUCCESS)return Pad2OsReject(L"SPMI static configuration memory",S);
 if(Config[18]!=2)return Pad2OsReject(L"SPMI bus count",EFI_COMPROMISED_DATA);
 UINT8 *Bus=(VOID *)(UINTN)Pad2OsQ(Config+24);
 if(Bus!=C->T+0x7160)return Pad2OsReject(L"SPMI bus record identity",EFI_COMPROMISED_DATA);
 S=Pad2OsRange(Bus,72,8,TRUE);if(S!=EFI_SUCCESS)return Pad2OsReject(L"SPMI static bus memory",S);
 if(Bus[23])return Pad2OsReject(L"SPMI dynamic mapping enabled",EFI_UNSUPPORTED);
 CHAR16 Text[160];UnicodeSPrint(Text,sizeof(Text),L"Verified normal SPMI route: bus 0, slave %u, register 0x%04x, one byte.\r\n",C->Slave,C->Address);Pad2Message(Text);
 return EFI_SUCCESS;
}
STATIC EFI_STATUS Pad2OsNative(VOID *Context,UINT8 *Value) {
 PAD2_OS_BYTE *C=Context;
 EFI_STATUS S=((EFI_STATUS(EFIAPI *)(UINT8,UINT32,UINT8,UINT32,UINT8 *))(UINTN)C->Sdam[1])(0,15,30,1,Value);
 CHAR16 Text[128];UnicodeSPrint(Text,sizeof(Text),L"SDAM read: %r; byte 0x%02x\r\n",S,(UINT32)*Value);Pad2Message(Text);return S;
}
STATIC EFI_STATUS Pad2OsDirect(VOID *Context,UINT8 *Value,UINT32 *Bytes) {
 PAD2_OS_BYTE *C=Context;
 UINT32 R=((UINT32(EFIAPI *)(VOID *,UINT32,UINT32,UINT32,UINT32,UINT8 *,UINT32,UINT32 *))(UINTN)C->Spmi[1])
  (C->Spmi,0,C->Slave,1,C->Address,Value,1,Bytes);
 CHAR16 Text[128];UnicodeSPrint(Text,sizeof(Text),L"SPMI read: native %u; bytes %u; byte 0x%02x\r\n",R,*Bytes,(UINT32)*Value);Pad2Message(Text);
 return R?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
STATIC EFI_STATUS Pad2OsWriteZero(VOID *Context) {
 PAD2_OS_BYTE *C=Context;UINT8 Zero=0;
 UINT32 R=((UINT32(EFIAPI *)(VOID *,UINT32,UINT32,UINT32,UINT32,UINT8 *,UINT32))(UINTN)C->Spmi[2])
  (C->Spmi,0,C->Slave,1,C->Address,&Zero,1);
 CHAR16 Text[96];UnicodeSPrint(Text,sizeof(Text),L"Single OS-byte write: native %u\r\n",R);Pad2Message(Text);
 return R?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
#ifndef PAD2_OS_BYTE_LOAD
STATIC VOID Pad2OsByteProbe(UINT64 *Sdam,UINT64 *Charger) {
 PAD2_OS_BYTE C={0};C.Sdam=Sdam;C.Charger=Charger;
 PAD2_OS_BYTE_OPS O={&C,Pad2OsResolve,Pad2OsNative,Pad2OsDirect,Pad2OsWriteZero};UINTN Step=0;
 EFI_STATUS S=Pad2OsByteTransition(&O,&Step);
 if(S!=EFI_SUCCESS){CHAR16 Text[96];UnicodeSPrint(Text,sizeof(Text),L"OS-byte test stopped at step %u.\r\n",(UINT32)Step);Pad2Message(Text);Pad2Stop(L"Single PMIC OS-byte transition",S);}
 Pad2Message(L"SINGLE PMIC OS-BYTE TRANSITION VERIFIED\r\nBoth read interfaces returned 0x00. No firmware started.\r\nPhysical reset required.\r\n");
 for(;;)CpuDeadLoop();
}

#endif
