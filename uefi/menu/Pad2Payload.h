#ifndef PAD2_PAYLOAD_H
#define PAD2_PAYLOAD_H
#define PAD2_WINDOW_FIRST 0xA8000000ULL
#define PAD2_WINDOW_END 0xB8000000ULL
#define PAD2_PAYLOAD_OFFSET 0x800000ULL
typedef struct {
  UINT8 Magic[8];
  UINT64 TotalSize;
  UINT64 KernelOffset, KernelSize, DtbOffset, DtbSize;
  UINT64 InitrdOffset, InitrdSize, CommandOffset, CommandSize;
  UINT64 AndroidOffset, AndroidSize, SavedFdtOffset, SavedFdtCapacity;
} PAD2_RAM_HEADER;
static int Pad2ContainerValid(UINT64 Base, UINT64 Span) {
  return Base >= PAD2_WINDOW_FIRST && Base < PAD2_WINDOW_END && !(Base & 4095) &&
    Span >= PAD2_PAYLOAD_OFFSET + sizeof(PAD2_RAM_HEADER) && Span <= PAD2_WINDOW_END - Base;
}
static int Pad2PartValid(const PAD2_RAM_HEADER *H, UINT64 Offset, UINT64 Size) {
  return Offset >= sizeof(*H) && Size && Offset <= H->TotalSize && Size <= H->TotalSize - Offset;
}
static int Pad2PayloadValid(const PAD2_RAM_HEADER *H, UINT64 Capacity) {
  static const UINT8 Magic[8] = {'P','A','D','2','E','F','I','2'};
  unsigned I;
  const UINT64 Pairs[12] = {H->KernelOffset,H->KernelSize,H->DtbOffset,H->DtbSize,
    H->InitrdOffset,H->InitrdSize,H->CommandOffset,H->CommandSize,
    H->AndroidOffset,H->AndroidSize,H->SavedFdtOffset,H->SavedFdtCapacity};
  for (I=0; I<7; ++I) if (H->Magic[I]!=Magic[I]) return 0;
  if (H->Magic[7]!='2' && H->Magic[7]!='3') return 0;
  if (H->TotalSize < sizeof(*H) || H->TotalSize > Capacity) return 0;
  /* V3 contains only Android and the reserved native FDT workspace.
   * Linux is external; reject stale or partial embedded descriptors. */
  if (H->Magic[7]=='3') {
    for (I=0; I<8; ++I) if (Pairs[I]!=0) return 0;
    return Pad2PartValid(H,H->AndroidOffset,H->AndroidSize) &&
      Pad2PartValid(H,H->SavedFdtOffset,H->SavedFdtCapacity) &&
      H->AndroidOffset+H->AndroidSize<=H->SavedFdtOffset &&
      !(H->AndroidOffset & 4095) && !(H->SavedFdtOffset & 7) &&
      H->SavedFdtCapacity<=0x200000;
  }
  for (I=0; I<6; ++I) {
    if (!Pad2PartValid(H,Pairs[2*I],Pairs[2*I+1])) return 0;
    if (I<5 && Pairs[2*I]+Pairs[2*I+1]>Pairs[2*I+2]) return 0;
  }
  return !(H->DtbOffset & 7) && !(H->CommandOffset & 1) &&
    !(H->AndroidOffset & 4095) && !(H->SavedFdtOffset & 7) &&
    H->CommandSize>=2 && H->CommandSize<=8192 && !(H->CommandSize & 1) &&
    H->SavedFdtCapacity<=0x200000;
}
static UINT32 Pad2Be32(const UINT8 *P) {
  return ((UINT32)P[0]<<24)|((UINT32)P[1]<<16)|((UINT32)P[2]<<8)|P[3];
}
#endif
