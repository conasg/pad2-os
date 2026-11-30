/* Private Pad2 control: splash-buffer RAM only; no display register access. */
#include <Library/ArmLib.h>
#include <Library/CacheMaintenanceLib.h>
STATIC VOID Pad2Mark (UINTN Stage) {
  UINTN Column, X, Y;
  volatile UINT32 *Row;
  /* Redraw all preceding stages after any console/debug framebuffer clear. */
  for (Column = 0; Column < 9; ++Column) {
    UINT32 Color = Column < Stage ? 0x0000FF00 : 0x00202020;
    for (Y = 64; Y < 128; ++Y) {
      Row = (volatile UINT32 *)(UINTN)(0xD5100000 + Y * 12000 + (64 + Column * 160) * 4);
      for (X = 0; X < 128; ++X) Row[X] = Color;
      WriteBackDataCacheRange ((VOID *)Row, 128 * 4);
    }
  }
  ArmDataSynchronizationBarrier ();
}
