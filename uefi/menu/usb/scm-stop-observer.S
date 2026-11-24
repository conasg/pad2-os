/* Replace exactly SMC #0 at native6FCC with B to this bridge. The original
 * CMP/B.GT continuation and result stores at6FD0 are left untouched. */
.text
.macro SAVE
 sub sp,sp,#176
 stp x0,x1,[sp,#0]
 stp x2,x3,[sp,#16]
 stp x4,x5,[sp,#32]
 stp x6,x7,[sp,#48]
 stp x8,x9,[sp,#64]
 stp x10,x11,[sp,#80]
 stp x12,x13,[sp,#96]
 stp x14,x15,[sp,#112]
 stp x16,x17,[sp,#128]
 stp x18,x30,[sp,#144]
 mrs x9,nzcv
 str x9,[sp,#160]
.endm
.macro RESTORE
 ldr x9,[sp,#160]
 msr nzcv,x9
 ldp x0,x1,[sp,#0]
 ldp x2,x3,[sp,#16]
 ldp x4,x5,[sp,#32]
 ldp x6,x7,[sp,#48]
 ldp x8,x9,[sp,#64]
 ldp x10,x11,[sp,#80]
 ldp x12,x13,[sp,#96]
 ldp x14,x15,[sp,#112]
 ldp x16,x17,[sp,#128]
 ldp x18,x30,[sp,#144]
 add sp,sp,#176
.endm
.global scm_stop_observer_smc
scm_stop_observer_smc:
 SAVE
 mov x0,sp
 bl scm_stop_observer_before
 RESTORE
.global scm_stop_observer_smc_instruction
scm_stop_observer_smc_instruction:
 smc #0
 SAVE
 mov x0,sp
 bl scm_stop_observer_after
 RESTORE
 b native_smc_return
