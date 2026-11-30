#ifndef PAD2_DXE_TRACE_H
#define PAD2_DXE_TRACE_H
STATIC inline VOID Pad2Trace (UINTN Stage, UINT64 Value) {
  (VOID)Stage;
  (VOID)Value;
}
STATIC inline VOID Pad2TraceDriver (UINTN Stage, CONST EFI_GUID *Guid, UINT64 Value) {
  (VOID)Stage;
  (VOID)Guid;
  (VOID)Value;
}
#endif
