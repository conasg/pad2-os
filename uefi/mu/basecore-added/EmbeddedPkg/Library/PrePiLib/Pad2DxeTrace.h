/* Private AArch64 Pad2 probe: only existing splash-buffer RAM is written.
 * No constructors, allocations, protocols, formatted output, or device registers.
 * Preserve the prior marker row (y64) and address barcode (y192).
 */
#ifndef PAD2_DXE_TRACE_H
#define PAD2_DXE_TRACE_H
#ifndef PAD2_FB_BASE
#define PAD2_FB_BASE ((UINTN)0xD5100000)
#endif
#ifndef PAD2_TRACE_FLUSH_ROW
STATIC inline VOID Pad2TraceFlushRow (volatile UINT32 *Row, UINTN Bytes) {
  UINTN Ctr, Line, Address, End = (UINTN)Row + Bytes;
  __asm__ volatile ("mrs %0, ctr_el0" : "=r" (Ctr));
  Line = (UINTN)4 << ((Ctr >> 16) & 15);
  for (Address = (UINTN)Row & ~(Line - 1); Address < End; Address += Line) {
    __asm__ volatile ("dc cvac, %0" :: "r" (Address) : "memory");
  }
}
#define PAD2_TRACE_FLUSH_ROW(P,N) Pad2TraceFlushRow ((P),(N))
#define PAD2_TRACE_BARRIER() __asm__ volatile ("dsb sy" ::: "memory")
#endif

STATIC inline VOID Pad2TraceText (UINTN YBase, CONST CHAR8 *Text) {
  /* Five columns of seven bits, rendered at scale six (30x42 pixels). */
  STATIC CONST CHAR8 Letters[] = "0123456789ABCDEFSTGUVLI:- ";
  STATIC CONST UINT8 Glyph[][5] = {
    {0x3e,0x51,0x49,0x45,0x3e}, {0,0x42,0x7f,0x40,0},
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4b,0x31},
    {0x18,0x14,0x12,0x7f,0x10}, {0x27,0x45,0x45,0x45,0x39},
    {0x3c,0x4a,0x49,0x49,0x30}, {1,0x71,9,5,3},
    {0x36,0x49,0x49,0x49,0x36}, {6,0x49,0x49,0x29,0x1e},
    {0x7e,0x11,0x11,0x11,0x7e}, {0x7f,0x49,0x49,0x49,0x36},
    {0x3e,0x41,0x41,0x41,0x22}, {0x7f,0x41,0x41,0x22,0x1c},
    {0x7f,0x49,0x49,0x49,0x41}, {0x7f,9,9,9,1},
    {0x46,0x49,0x49,0x49,0x31}, {1,1,0x7f,1,1},
    {0x3e,0x41,0x49,0x49,0x7a}, {0x3f,0x40,0x40,0x40,0x3f},
    {0x1f,0x20,0x40,0x20,0x1f}, {0x7f,0x40,0x40,0x40,0x40},
    {0,0x41,0x7f,0x41,0}, {0,0x36,0x36,0,0},
    {8,8,8,8,8}, {0,0,0,0,0}
  };
  UINTN I, X, Y, K;
  for (I = 0; I < 44; ++I) {
    CHAR8 C = Text[I];
    for (K = 0; K < sizeof (Letters) - 1 && Letters[K] != C; ++K) {}
    if (K == sizeof (Letters) - 1) K = sizeof (Letters) - 2;
    for (Y = 0; Y < 48; ++Y) {
      volatile UINT32 *Row = (volatile UINT32 *)(PAD2_FB_BASE + (YBase + Y) * 12000 + (64 + I * 36) * 4);
      for (X = 0; X < 36; ++X) {
        Row[X] = (X < 30 && Y < 42 && (Glyph[K][X / 6] & (1U << (Y / 6)))) ? 0x00FFFFFF : 0x00000000;
      }
      PAD2_TRACE_FLUSH_ROW (Row, 36 * 4);
    }
  }
  PAD2_TRACE_BARRIER ();
}

STATIC inline VOID Pad2TraceHex (CHAR8 *Dest, UINT64 Value, UINTN Digits) {
  STATIC CONST CHAR8 Hex[] = "0123456789ABCDEF";
  UINTN I;
  for (I = 0; I < Digits; ++I) Dest[I] = Hex[(Value >> ((Digits - I - 1) * 4)) & 15];
}

STATIC inline VOID Pad2Trace (UINTN Stage, UINT64 Value) {
  CHAR8 Line[44];
  UINTN I;
  for (I = 0; I < sizeof (Line); ++I) Line[I] = ' ';
  Line[0]='S'; Line[1]='T'; Line[2]='A'; Line[3]='G'; Line[4]='E';
  Pad2TraceHex (&Line[6], Stage, 2);
  Pad2TraceText (320, Line);
  Line[0]='V'; Line[1]='A'; Line[2]='L'; Line[3]='U'; Line[4]='E';
  for (I = 5; I < sizeof (Line); ++I) Line[I] = ' ';
  Pad2TraceHex (&Line[6], Value, 16);
  Pad2TraceText (384, Line);
}

STATIC inline VOID Pad2TraceDriver (UINTN Stage, CONST EFI_GUID *Guid, UINT64 Value) {
  CHAR8 Line[44];
  UINTN I;
  Pad2Trace (Stage, Value);
  for (I = 0; I < sizeof (Line); ++I) Line[I] = ' ';
  Line[0]='G'; Line[1]='U'; Line[2]='I'; Line[3]='D';
  Pad2TraceHex (&Line[5], Guid->Data1, 8); Line[13]='-';
  Pad2TraceHex (&Line[14], Guid->Data2, 4); Line[18]='-';
  Pad2TraceHex (&Line[19], Guid->Data3, 4); Line[23]='-';
  for (I = 0; I < 2; ++I) Pad2TraceHex (&Line[24+I*2], Guid->Data4[I], 2);
  Line[28]='-';
  for (I = 2; I < 8; ++I) Pad2TraceHex (&Line[29+(I-2)*2], Guid->Data4[I], 2);
  Pad2TraceText (448, Line);
}
#endif
