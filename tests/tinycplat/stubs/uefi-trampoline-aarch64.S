/* Stack-switch trampoline for the UEFI stub, aarch64.
 *
 * Entered from the stub's C code under AAPCS: x0 = own stack
 * top, x1 = payload base, x2 = bootinfo pointer.  Saves the
 * firmware context, switches to the stub's own stack, masks
 * D/A/I/F (the -kernel variant likewise enters its payload
 * with DAIF masked) and calls the payload base with the
 * bootinfo as the first argument.  The payload's result in
 * w0 is the trampoline's result.
 */
    .text
    .globl uefi_enter
uefi_enter:
    stp x29, x30, [sp, #-16]!
    stp x19, x20, [sp, #-16]!
    stp x21, x22, [sp, #-16]!
    stp x23, x24, [sp, #-16]!
    stp x25, x26, [sp, #-16]!
    stp x27, x28, [sp, #-16]!
    mov x19, sp             /* firmware stack, below the saves */
    mov sp, x0              /* own stack (16-byte aligned top) */
    msr daifset, #0xf
    mov x0, x2              /* payload arg 0 = bootinfo */
    blr x1
    mov sp, x19
    ldp x27, x28, [sp], #16
    ldp x25, x26, [sp], #16
    ldp x23, x24, [sp], #16
    ldp x21, x22, [sp], #16
    ldp x19, x20, [sp], #16
    ldp x29, x30, [sp], #16
    ret
