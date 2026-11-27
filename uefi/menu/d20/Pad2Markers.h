#include <Library/ArmLib.h>
#include <Library/CacheMaintenanceLib.h>
STATIC VOID Pad2Mark (UINTN Stage) {
  volatile UINT64 *P = (volatile UINT64 *)(UINTN)0xD5100000;
  UINTN I;
  if (Stage != 5) return;
  for (I = 0; I < (3000 * 2120 * 4) / 8; ++I) P[I] = 0;
  WriteBackDataCacheRange ((VOID *)(UINTN)0xD5100000, 3000 * 2120 * 4);
  ArmDataSynchronizationBarrier ();
}
