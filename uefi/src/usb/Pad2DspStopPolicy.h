#ifndef PAD2_DSP_STOP_POLICY_H
#define PAD2_DSP_STOP_POLICY_H
/* SMP2P v1 layout recovered from retained Smp2pDxe 2BB4/3514/3644.
 * Host0 -> host2 uses item429; host2 -> host0 uses item443. No IRQ handler,
 * QMI status shortcut, peer-memory write, or PAS bypass belongs here. */
#define PAD2_DSP_WIRE_BYTES 340u
#define PAD2_DSP_STOP_BIT 1u
#define PAD2_DSP_ACK_BIT 8u
#define PAD2_DSP_READY_BIT 2u
STATIC UINT16 Pad2DspU16(CONST UINT8 *P){return (UINT16)(P[0]|((UINT16)P[1]<<8));}
STATIC UINT32 Pad2DspU32(CONST UINT8 *P){return (UINT32)P[0]|((UINT32)P[1]<<8)|((UINT32)P[2]<<16)|((UINT32)P[3]<<24);}
STATIC VOID Pad2DspPut16(UINT8 *P,UINT16 V){P[0]=(UINT8)V;P[1]=(UINT8)(V>>8);}
STATIC VOID Pad2DspPut32(UINT8 *P,UINT32 V){for(UINTN I=0;I<4;++I)P[I]=(UINT8)(V>>(I*8));}
STATIC EFI_STATUS Pad2DspPeer(CONST UINT8 *P,UINTN Bytes,UINT32 *Value,UINTN *Index){
 if(Bytes<20||Bytes>4096)return EFI_BAD_BUFFER_SIZE;
 if(Pad2DspU32(P)!=0x504d5324u)return EFI_COMPROMISED_DATA;
 if(Pad2DspU32(P+4)!=0x101)return EFI_UNSUPPORTED;
 if(Pad2DspU16(P+8)!=2||Pad2DspU16(P+10)!=0)return EFI_COMPROMISED_DATA;
 UINTN Total=Pad2DspU16(P+12),Valid=Pad2DspU16(P+14);
 if(!Total||Total>16||Valid>Total||20+Total*20>Bytes)return EFI_COMPROMISED_DATA;
 /* SSR-done/ack are not a stop acknowledgement. Never acknowledge a restart. */
 if(Pad2DspU32(P+16))return EFI_ACCESS_DENIED;
 CONST CHAR8 Name[16]="slave-kernel";UINTN Found=0;
 for(UINTN I=0;I<Valid;++I){CONST UINT8 *E=P+20+I*20;
  BOOLEAN End=FALSE;for(UINTN J=0;J<16;++J){if(!E[J])End=TRUE;else if(End)return EFI_COMPROMISED_DATA;}
  if(!End)return EFI_COMPROMISED_DATA;
  /* Reject duplicate peer names, including target aliases. */
  for(UINTN J=0;J<I;++J)if(!CompareMem(E,P+20+J*20,16))return EFI_COMPROMISED_DATA;
  if(!CompareMem(E,Name,16)){Found++;*Index=I;*Value=Pad2DspU32(E+16);}
 }
 if(Found!=1)return EFI_NOT_FOUND;
 return EFI_SUCCESS;
}
STATIC VOID Pad2DspInit(UINT8 *P){
 SetMem(P,PAD2_DSP_WIRE_BYTES,0);Pad2DspPut32(P,0x504d5324u);Pad2DspPut32(P+4,0x101);
 Pad2DspPut16(P+10,2);Pad2DspPut16(P+12,16);
}
STATIC VOID Pad2DspEntry(UINT8 *P){
 CONST CHAR8 Name[16]="master-kernel";CopyMem(P+20,Name,16);Pad2DspPut16(P+14,1);
}
/* Full owned allocation identity, not merely a pointer or request-bit test. */
STATIC BOOLEAN Pad2DspOwn(CONST UINT8 *P,UINT32 Request,BOOLEAN Entry){
 UINT8 Expected[PAD2_DSP_WIRE_BYTES];Pad2DspInit(Expected);
 if(Entry){Pad2DspEntry(Expected);Pad2DspPut32(Expected+36,Request);}
 return CompareMem(P,Expected,sizeof(Expected))==0;
}
/* Transport callbacks qualify the whole shared allocation before returning it.
 * They use original SMEM/IPC services. All protocol writes below are to the new
 * outgoing allocation; the peer is always read-only. Outer waits are bounded;
 * existing native service internals are not claimed bounded by these loops. */
typedef struct {
 volatile UINT32 *Tx,*Rx;UINTN TxBytes,RxBytes,Index,Polls,Phase;
 UINT32 Initial,Latest,PeerVersion,PeerFlags;EFI_STATUS Status,ClearStatus;
 BOOLEAN Created,Published,Prepared,Requested,Acknowledged,Cleared,Complete,Existing,Nonzero;
 UINTN ExistingAt,ExistingBytes;
} PAD2_DSP_STOP;
STATIC PAD2_DSP_STOP mPad2DspStop;
STATIC EFI_STATUS Pad2DspBuffer(volatile UINT32 *P,UINTN Bytes){
 UINTN At=(UINTN)P;if(!At||(At&3)||Bytes<20||Bytes>4096||At>MAX_UINTN-Bytes)return EFI_COMPROMISED_DATA;
 return EFI_SUCCESS;
}
STATIC VOID Pad2DspCopy(UINT8 *To,volatile UINT32 *From){
 for(UINTN I=0;I<PAD2_DSP_WIRE_BYTES/4;++I)Pad2DspPut32(To+I*4,From[I]);MemoryFence();
}
STATIC BOOLEAN Pad2DspOwned(UINT32 Value,BOOLEAN Entry){
 if(!mPad2DspStop.Created||!mPad2DspStop.Tx)return FALSE;
 UINT8 Snapshot[PAD2_DSP_WIRE_BYTES];Pad2DspCopy(Snapshot,mPad2DspStop.Tx);return Pad2DspOwn(Snapshot,Value,Entry);
}
STATIC EFI_STATUS Pad2DspReadPeer(UINT32 *Value){
 volatile UINT32 *P=NULL;UINTN Bytes=0;
 EFI_STATUS S=Pad2DspLookup(443,&P,&Bytes);if(S!=EFI_SUCCESS)return S;
 S=Pad2DspBuffer(P,Bytes);if(S!=EFI_SUCCESS)return S;
 if(Bytes<PAD2_DSP_WIRE_BYTES)return EFI_BAD_BUFFER_SIZE;
 if((UINTN)P<(UINTN)mPad2DspStop.Tx+mPad2DspStop.TxBytes&&
    (UINTN)mPad2DspStop.Tx<(UINTN)P+Bytes)return EFI_COMPROMISED_DATA;
 if(mPad2DspStop.Rx&&(P!=mPad2DspStop.Rx||Bytes!=mPad2DspStop.RxBytes))return EFI_COMPROMISED_DATA;
 mPad2DspStop.Rx=P;mPad2DspStop.RxBytes=Bytes;
 UINT8 A[PAD2_DSP_WIRE_BYTES],B[PAD2_DSP_WIRE_BYTES];Pad2DspCopy(A,P);Pad2DspCopy(B,P);
 if(CompareMem(A,B,sizeof(A)))return EFI_NOT_READY;
 mPad2DspStop.PeerVersion=Pad2DspU32(A+4);mPad2DspStop.PeerFlags=Pad2DspU32(A+16);
 if(!mPad2DspStop.PeerVersion)return EFI_NOT_READY;
 /* While negotiating, no peer entry is required yet. Header still checked. */
 UINTN Index=0;S=Pad2DspPeer(A,Bytes,Value,&Index);
 if(S==EFI_SUCCESS){mPad2DspStop.Latest=*Value;mPad2DspStop.Index=Index;}
 return S;
}
STATIC EFI_STATUS Pad2DspPrepare(VOID){
 PAD2_DSP_STOP *D=&mPad2DspStop;
 if(D->Phase)return EFI_ALREADY_STARTED;D->Phase=1;
 volatile UINT32 *P=NULL;UINTN Bytes=0;EFI_STATUS S=Pad2DspLookup(429,&P,&Bytes);
 if(S!=EFI_NOT_FOUND||P){D->Existing=TRUE;D->ExistingAt=(UINTN)P;D->ExistingBytes=Bytes;S=S==EFI_SUCCESS?EFI_ACCESS_DENIED:S;goto Done;}
 S=Pad2DspAllocate(&P,&Bytes);if(S!=EFI_SUCCESS)goto Done;
 S=Pad2DspBuffer(P,Bytes);if(S!=EFI_SUCCESS)goto Done;
 if(Bytes<PAD2_DSP_WIRE_BYTES){S=EFI_BAD_BUFFER_SIZE;goto Done;}
 /* Check the other named allocation before the first outgoing header write. */
 volatile UINT32 *Peer=NULL;UINTN PeerBytes=0;S=Pad2DspLookup(443,&Peer,&PeerBytes);
 if(S==EFI_SUCCESS){
  S=Pad2DspBuffer(Peer,PeerBytes);if(S!=EFI_SUCCESS)goto Done;
  if((UINTN)Peer<(UINTN)P+Bytes&&(UINTN)P<(UINTN)Peer+PeerBytes){S=EFI_COMPROMISED_DATA;goto Done;}
  D->Rx=Peer;D->RxBytes=PeerBytes;
 }else if(S!=EFI_NOT_FOUND||Peer)goto Done;
 /* Existing/nonzero data is never adopted, even after allocation success. */
 for(UINTN I=0;I<PAD2_DSP_WIRE_BYTES/4;++I)if(P[I]){D->Nonzero=TRUE;S=EFI_ACCESS_DENIED;goto Done;}
 D->Tx=P;D->TxBytes=Bytes;D->Created=TRUE;
 UINT8 Expected[PAD2_DSP_WIRE_BYTES];Pad2DspInit(Expected);
 /* Publish version last, matching native SMP2P publication barriers. */
 for(UINTN I=0;I<PAD2_DSP_WIRE_BYTES/4;++I)P[I]=I==1?0:Pad2DspU32(Expected+I*4);
 MemoryFence();P[1]=0x101;MemoryFence();
 if(!Pad2DspOwned(0,FALSE)){S=EFI_COMPROMISED_DATA;goto Done;}
 S=Pad2DspSignal();if(S!=EFI_SUCCESS)goto Done;D->Phase=2;
 /* Wait for matching v1/SSR-ack negotiation. Peer entry may follow publication. */
 for(D->Polls=0;D->Polls<5000;++D->Polls){
  UINT32 Value=0;S=Pad2DspReadPeer(&Value);
  if(S!=EFI_SUCCESS&&S!=EFI_NOT_FOUND&&S!=EFI_NOT_READY)goto Done;
  if(D->PeerVersion==0x101)break;
  Pad2DspWait();
 }
 if(D->Polls==5000){S=EFI_TIMEOUT;goto Done;}
 if(!Pad2DspOwned(0,FALSE)){S=EFI_COMPROMISED_DATA;goto Done;}
 CONST CHAR8 Name[16]="master-kernel";
 for(UINTN I=0;I<4;++I)P[5+I]=Pad2DspU32((CONST UINT8 *)Name+I*4);
 P[9]=0;MemoryFence();P[3]=0x10010;MemoryFence();D->Published=TRUE;
 if(!Pad2DspOwned(0,TRUE)){S=EFI_COMPROMISED_DATA;goto Done;}
 S=Pad2DspSignal();if(S!=EFI_SUCCESS)goto Done;D->Phase=3;
 for(D->Polls=0;D->Polls<5000;++D->Polls){
  UINT32 Value=0;S=Pad2DspReadPeer(&Value);
  if(S==EFI_SUCCESS){if(Value&PAD2_DSP_ACK_BIT){S=EFI_ACCESS_DENIED;goto Done;}
   if(Value&PAD2_DSP_READY_BIT){D->Initial=Value;D->Prepared=TRUE;D->Phase=4;goto Done;}}
  else if(S!=EFI_NOT_FOUND&&S!=EFI_NOT_READY)goto Done;
  Pad2DspWait();
 }
 S=EFI_TIMEOUT;
Done:D->Status=S;return S;
}
STATIC EFI_STATUS Pad2DspClear(VOID){
 PAD2_DSP_STOP *D=&mPad2DspStop;
 if(!D->Requested||!Pad2DspOwned(PAD2_DSP_STOP_BIT,TRUE))return EFI_COMPROMISED_DATA;
 D->Tx[9]=0;MemoryFence();
 if(!Pad2DspOwned(0,TRUE))return EFI_COMPROMISED_DATA;
 D->Cleared=TRUE;return Pad2DspSignal();
}
STATIC EFI_STATUS Pad2DspRequestStop(VOID){
 PAD2_DSP_STOP *D=&mPad2DspStop;EFI_STATUS S=EFI_ACCESS_DENIED;UINT32 Value=0;
 if(!D->Prepared||D->Requested||D->Complete)return S;
 D->Phase=5;
 if(!Pad2DspOwned(0,TRUE)){S=EFI_COMPROMISED_DATA;goto Done;}
 S=Pad2DspReadPeer(&Value);if(S!=EFI_SUCCESS)goto Done;
 if((Value&PAD2_DSP_ACK_BIT)||!(Value&PAD2_DSP_READY_BIT)){S=EFI_ACCESS_DENIED;goto Done;}
 D->Tx[9]=PAD2_DSP_STOP_BIT;MemoryFence();D->Requested=TRUE;D->Phase=6;
 if(!Pad2DspOwned(PAD2_DSP_STOP_BIT,TRUE)){S=EFI_COMPROMISED_DATA;goto Clear;}
 S=Pad2DspSignal();if(S!=EFI_SUCCESS)goto Clear;
 for(D->Polls=0;D->Polls<5000;++D->Polls){
  S=Pad2DspReadPeer(&Value);
  if(S==EFI_SUCCESS){if(Value&PAD2_DSP_ACK_BIT){D->Acknowledged=TRUE;break;}}
  else if(S!=EFI_NOT_READY)goto Clear;
  Pad2DspWait();
 }
 if(!D->Acknowledged)S=EFI_TIMEOUT;
Clear:
 D->ClearStatus=Pad2DspClear();
 if(D->ClearStatus!=EFI_SUCCESS)S=D->ClearStatus;
 if(S==EFI_SUCCESS&&D->Acknowledged&&D->Cleared){D->Complete=TRUE;D->Phase=7;}
Done:D->Status=S;return S;
}
#endif
