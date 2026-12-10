/* tccflatsup-aarch64.s - setjmp/longjmp for the compiler
 * library's flat support unit (tccflatsup.c), aarch64.
 *
 * Assembled by TCC's own assembler as part of the flat
 * libtcc archives. The compiler core's error recovery
 * (TCC_ERROR_SETJMP in libtcc.c) needs a working
 * setjmp/longjmp for the architecture the library itself
 * runs on; the flat environment's header set declares
 * setjmp (through the C library headers the core is compiled
 * with) but no flat library provides it, so the compiler
 * library carries its own. Buffer layout (the core's
 * jmp_buf allocations contain it with room to spare):
 * x19-x28, x29, x30, sp, then d8-d15 - the callee-saved
 * register set of the AAPCS64 procedure call standard.
 * _setjmp saves no signal mask, matching the _setjmp the
 * core calls. */

    .text

    .globl _setjmp
    .globl setjmp
_setjmp:
setjmp:
    stp x19, x20, [x0, #0]
    stp x21, x22, [x0, #16]
    stp x23, x24, [x0, #32]
    stp x25, x26, [x0, #48]
    stp x27, x28, [x0, #64]
    stp x29, x30, [x0, #80]
    mov x1, sp
    str x1, [x0, #96]
    stp d8, d9, [x0, #104]
    stp d10, d11, [x0, #120]
    stp d12, d13, [x0, #136]
    stp d14, d15, [x0, #152]
    mov x0, #0
    ret

    .globl longjmp
    .globl _longjmp
    .globl __longjmp
longjmp:
_longjmp:
__longjmp:
    ldp x19, x20, [x0, #0]
    ldp x21, x22, [x0, #16]
    ldp x23, x24, [x0, #32]
    ldp x25, x26, [x0, #48]
    ldp x27, x28, [x0, #64]
    ldp x29, x30, [x0, #80]
    ldr x2, [x0, #96]
    mov sp, x2
    ldp d8, d9, [x0, #104]
    ldp d10, d11, [x0, #120]
    ldp d12, d13, [x0, #136]
    ldp d14, d15, [x0, #152]
    mov x0, x1
    cbnz x0, tinyc_longjmp_go
    mov x0, #1              /* longjmp(buf, 0) returns 1 */
tinyc_longjmp_go:
    ret
