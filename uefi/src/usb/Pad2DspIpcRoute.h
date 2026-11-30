#ifndef PAD2_DSP_IPC_ROUTE_H
#define PAD2_DSP_IPC_ROUTE_H
/* Native IPCC 2B88/25EC map a logical client ID to its table INDEX.
 * Read only the pinned image's configuration; never initialize another handle. */
STATIC EFI_STATUS Pad2DspIpcRoute(CONST UINT8 *Base,UINTN Bytes,
 CONST UINT8 *PinnedClients,UINT64 *Expected,UINT64 *Actual,UINT32 *Local,UINT32 *Index){
 CONST UINT8 Header[8]={0,0,8,0,16,0,5,1};
 UINT64 Records=0,Physical=0,Clients=0;UINT32 Count=0,Matches=0;
 *Expected=0;*Actual=0;*Local=0;*Index=MAX_UINT32;
 if(!Base||!PinnedClients||Bytes!=0x9000||(UINTN)Base>MAX_UINTN-Bytes)return EFI_COMPROMISED_DATA;
 CopyMem(&Records,Base+0x75c0,8);CopyMem(&Count,Base+0x75c8,4);CopyMem(Local,Base+0x75cc,4);
 CopyMem(&Physical,Base+0x7528,8);CopyMem(Actual,Base+0x7530,8);CopyMem(&Clients,Base+0x7538,8);
 if(Records!=(UINTN)Base+0x7520||Count!=5||*Local!=8||Physical!=0x400000||
    Clients!=(UINTN)Base+0x7110||CompareMem(Base+0x7520,Header,sizeof(Header))||
    CompareMem(Base+0x7110,PinnedClients,256))return EFI_COMPROMISED_DATA;
 for(UINT32 I=0;I<16;++I){UINT32 Id=0;CopyMem(&Id,Base+0x7118+16*I,4);
  if(Id==*Local){*Index=I;Matches++;}}
 if(Matches!=1)return EFI_COMPROMISED_DATA;
 /* Protocol zero: native physical base + (protocol << 18) + (index << 12). */
 *Expected=Physical+((UINT64)*Index<<12);
 return *Actual==*Expected?EFI_SUCCESS:EFI_COMPROMISED_DATA;
}
#endif
