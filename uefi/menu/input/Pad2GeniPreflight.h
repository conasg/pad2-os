/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Observation collector only: no MMIO, votes, firmware loading or transfers.
 * Reader must qualify mapping, power, clock/fabric/access and serialization.
 * A completed observation does not grant ownership or authorize engine use.
 */
#ifndef PAD2_GENI_PREFLIGHT_H
#define PAD2_GENI_PREFLIGHT_H
#include <stdint.h>
#include <stddef.h>
#define PAD2_GENI_REGISTERS 8u
#define PAD2_GENI_NOT_SPI 1u
#define PAD2_GENI_BUSY 2u
#define PAD2_GENI_FIFO_DISABLED 4u
#define PAD2_GENI_UNKNOWN_REVISION 8u
#define PAD2_GENI_UNKNOWN_FIFO 16u

typedef enum {Pad2GeniCaptureOk=0,Pad2GeniCaptureInvalid,Pad2GeniCaptureNotReady,
 Pad2GeniCaptureReadFailed,Pad2GeniCaptureGenerationChanged,
 Pad2GeniCaptureUnstable} PAD2_GENI_RESULT;
typedef struct {uint32_t Block,Offset;} PAD2_GENI_REGISTER; /* block0=wrapper1,1=SE4 */
typedef struct {
 uint64_t Generation;uint32_t Raw[PAD2_GENI_REGISTERS];unsigned Valid;
} PAD2_GENI_SNAPSHOT;
typedef struct {unsigned Pass,Index;uint64_t ReaderStatus;} PAD2_GENI_DIAG;
typedef struct {
 unsigned Major,Minor,Step,Protocol,TxDepth,RxDepth,TxWidth,RxWidth,Flags;
} PAD2_GENI_ASSESSMENT;
typedef uint64_t (*PAD2_GENI_READ_REG)(void *,unsigned,uint32_t,uint32_t *);
typedef uint64_t (*PAD2_GENI_READ_GENERATION)(void *,uint64_t *);
typedef struct {void *Context;PAD2_GENI_READ_REG Read;
 PAD2_GENI_READ_GENERATION ReadGeneration;} PAD2_GENI_READER;
static inline PAD2_GENI_REGISTER Pad2GeniRegister(unsigned i){
 PAD2_GENI_REGISTER r={UINT32_MAX,UINT32_MAX};
 switch(i){case 0:r.Block=0;r.Offset=4;break;
 case 1:r.Block=1;r.Offset=0;break;case 2:r.Block=1;r.Offset=4;break;
 case 3:r.Block=1;r.Offset=0x40;break;case 4:r.Block=1;r.Offset=0x64;break;
 case 5:r.Block=1;r.Offset=0x68;break;case 6:r.Block=1;r.Offset=0xe24;break;
 case 7:r.Block=1;r.Offset=0xe28;break;}
 return r;
}
/* Wrapper version controls the FIFO depth field: six bits before3.10, eight
 * bits from3.10 and later majors. Width is bits24..29. These are observations
 * only: no code here chooses a working FIFO/DMA backend or firmware payload.
 */
static inline PAD2_GENI_ASSESSMENT Pad2GeniAssess(const PAD2_GENI_SNAPSHOT *s){
 PAD2_GENI_ASSESSMENT a={0};
 if(!s||!s->Valid){a.Flags=PAD2_GENI_UNKNOWN_REVISION|PAD2_GENI_UNKNOWN_FIFO;return a;}
 a.Major=(s->Raw[0]>>28)&15u;a.Minor=(s->Raw[0]>>16)&4095u;a.Step=s->Raw[0]&65535u;
 a.Protocol=(s->Raw[5]>>8)&255u;
 unsigned mask=(a.Major>3||(a.Major==3&&a.Minor>=10))?255u:63u;
 a.TxDepth=(s->Raw[6]>>16)&mask;a.RxDepth=(s->Raw[7]>>16)&mask;
 a.TxWidth=(s->Raw[6]>>24)&63u;a.RxWidth=(s->Raw[7]>>24)&63u;
 if(a.Protocol!=1)a.Flags|=PAD2_GENI_NOT_SPI;
 if(s->Raw[3]&0x1001u)a.Flags|=PAD2_GENI_BUSY;
 if(s->Raw[4]&1u)a.Flags|=PAD2_GENI_FIFO_DISABLED;
 if(!a.Major||s->Raw[0]==UINT32_MAX)a.Flags|=PAD2_GENI_UNKNOWN_REVISION;
 if(!(a.Flags&PAD2_GENI_FIFO_DISABLED)&&(!a.TxDepth||!a.RxDepth||!a.TxWidth||!a.RxWidth))
  a.Flags|=PAD2_GENI_UNKNOWN_FIFO;
 return a;
}
/* Fixed two passes, no retry. Only the listed status/revision/parameter
 * registers are requested; never command, interrupt-clear, data FIFO, DMA
 * configuration or test-bus registers. Matching generations/reads do not
 * prove atomicity; the platform reader must manage concurrent ownership.
 * out/diag must not overlap the reader/context or each other.
 */
static inline PAD2_GENI_RESULT Pad2GeniCapture(const PAD2_GENI_READER *r,
 PAD2_GENI_SNAPSHOT *out,PAD2_GENI_DIAG *diag){
 PAD2_GENI_SNAPSHOT s={0};if(out)*out=s;
 if(diag){diag->Pass=0;diag->Index=UINT32_MAX;diag->ReaderStatus=0;}
 if(!r||!r->Read||!r->ReadGeneration||!out||!diag)return Pad2GeniCaptureInvalid;
 uint64_t generation=0,status=r->ReadGeneration(r->Context,&generation);
 diag->ReaderStatus=status;if(status)return Pad2GeniCaptureReadFailed;
 if(!generation)return Pad2GeniCaptureNotReady;
 s.Generation=generation;
 for(unsigned pass=1;pass<=2;pass++){
  diag->Pass=pass;
  for(unsigned i=0;i<PAD2_GENI_REGISTERS;i++){
   PAD2_GENI_REGISTER reg=Pad2GeniRegister(i);uint32_t value=0;diag->Index=i;
   status=r->Read(r->Context,reg.Block,reg.Offset,&value);diag->ReaderStatus=status;
   if(status)return Pad2GeniCaptureReadFailed;
   if(pass==1)s.Raw[i]=value;
   else if(s.Raw[i]!=value)return Pad2GeniCaptureUnstable;
  }
  generation=0;diag->Index=UINT32_MAX;
  status=r->ReadGeneration(r->Context,&generation);diag->ReaderStatus=status;
  if(status)return Pad2GeniCaptureReadFailed;
  if(generation!=s.Generation)return Pad2GeniCaptureGenerationChanged;
 }
 s.Valid=1;*out=s;diag->Pass=3;return Pad2GeniCaptureOk;
}
#endif
