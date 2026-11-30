// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <AsmMacroLib.h>
// Non-returning native AArch64 entry. x0=kernel, x1=preserved ABL DTB.
ASM_FUNC(Pad2JumpAndroid)
  mov x19, x0
  mov x20, x1
  msr daifset, #15
  bl WriteBackInvalidateDataCache
  bl InvalidateInstructionCache
  bl ArmDisableCachesAndMmu
  mov x0, x20
  mov x1, xzr
  mov x2, xzr
  mov x3, xzr
  dsb sy
  isb
  br x19
