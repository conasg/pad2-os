// SPDX-License-Identifier: BSD-2-Clause-Patent
STATIC VOID Pad2ConsoleScale(const UINT32 *Src, UINT32 *Dst, UINTN Width, UINTN Height) {
  for(UINTN Y=0;Y<Height*3;++Y)
    for(UINTN X=0;X<Width*3;++X)
      Dst[Y*Width*3+X]=Src[(Y/3)*Width+X/3];
}
