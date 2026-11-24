/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Offline prototype for the pinned vendor driver's pre-submit request format.
 * This is NOT a complete read-only driver and is not integrated into firmware.
 * build-ufs-restricted.py supplies separate private/secure-interface restrictions
 * for an offline copied-driver derivative. The policy alone does not supply
 * those restrictions. Never interpret this vendor structure as wire UPIU.
 */
#ifndef PAD2_UFS_READ_POLICY_H
#define PAD2_UFS_READ_POLICY_H
#include <stddef.h>
#include <stdint.h>

enum Pad2UfsDecision {
  Pad2UfsDeny = 0,
  Pad2UfsAllowRead = 1,
  Pad2UfsAllowInitialization = 2
};

static uint32_t Pad2UfsLe32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1]<<8 |
         (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static int Pad2UfsZero(const uint8_t *p, size_t n) {
  for (size_t i=0; i<n; ++i) if (p[i]) return 0;
  return 1;
}

/* Permit only request shapes recovered from this driver's constructors.
 * Flags/counters below are host-side little endian, except CDB/query operands.
 * The caller must separately validate transfer allocation/pointers and media
 * bounds. This policy limits command semantics, not DMA ownership or LBA scope.
 */
static enum Pad2UfsDecision
Pad2UfsClassifyRequest(const uint8_t *request, size_t size) {
  if (!request || size != 200) return Pad2UfsDeny;
  const uint8_t *u=request+72, *c=u+20;
  const uint32_t dma=Pad2UfsLe32(request+136);
  /* No query data-out extension, alternate command set, or UPIU data segment. */
  if (u[4] || u[8] || u[9] || u[10] || u[11] ||
      Pad2UfsLe32(u+36)) return Pad2UfsDeny;
  if (u[0] == 0) { /* NOP OUT: no SCSI command and no transferred data. */
    return request[1] == 0 && dma == 0 && u[1] == 0 && u[2] == 0 &&
           u[5] == 0 && Pad2UfsZero(u+12,24) ?
           Pad2UfsAllowInitialization : Pad2UfsDeny;
  }
  if (u[0] == 0x16) { /* QUERY REQUEST */
    if (request[1] || dma || u[1] || u[2] ||
        !Pad2UfsZero(u+12,8)) return Pad2UfsDeny;
    if (c[0] == 1 && u[5] == 1) { /* READ DESCRIPTOR */
      if (!c[6] && !c[7]) return Pad2UfsDeny;
      return Pad2UfsZero(c+4,2) && Pad2UfsZero(c+8,8) ?
             Pad2UfsAllowRead : Pad2UfsDeny;
    }
    if ((c[0] == 3 || c[0] == 5) && u[5] == 1) {
      return Pad2UfsZero(c+4,12) ? Pad2UfsAllowRead : Pad2UfsDeny;
    }
    /* fDeviceInit is the sole permitted flag mutation. It is needed for device
     * initialization; it is not sector writing, provisioning or boot selection.
     * WriteBooster, purge, write protection, descriptors and attributes denied.
     */
    if (c[0] == 6 && c[1] == 1 && u[5] == 0x81 &&
        Pad2UfsZero(c+2,14)) return Pad2UfsAllowInitialization;
    return Pad2UfsDeny;
  }
  if (u[0] != 1 || u[5]) return Pad2UfsDeny;
  const uint32_t expected=Pad2UfsLe32(u+12);
  const int ordinaryLun=u[2] <= 7;
  const int statusLun=ordinaryLun || u[2] == 0xd0 || u[2] == 0xc4;
  if (c[0] == 0 && statusLun && Pad2UfsZero(c+1,15)) {
    return !request[1] && !dma && !u[1] && !expected ?
           Pad2UfsAllowRead : Pad2UfsDeny;
  }
  if (c[0] == 0x1b && u[2] == 0xd0 && c[4] == 0x10 &&
      Pad2UfsZero(c+1,3) && Pad2UfsZero(c+5,11)) {
    return !request[1] && !dma && !u[1] && !expected ?
           Pad2UfsAllowInitialization : Pad2UfsDeny;
  }
  if (request[1] != 2 || u[1] != 0x40 || !dma || dma != expected)
    return Pad2UfsDeny;
  if ((c[0] == 3 || c[0] == 0x12) && statusLun) {
    return Pad2UfsZero(c+1,3) && Pad2UfsZero(c+5,11) && dma == c[4] ?
           Pad2UfsAllowRead : Pad2UfsDeny;
  }
  if (c[0] == 0x28 && ordinaryLun) {
    const uint32_t blocks=(uint32_t)c[7]*256+c[8];
    return !c[1] && !c[6] && Pad2UfsZero(c+9,7) && blocks &&
           dma == blocks*4096 ? Pad2UfsAllowRead : Pad2UfsDeny;
  }
  return Pad2UfsDeny;
}
#endif
