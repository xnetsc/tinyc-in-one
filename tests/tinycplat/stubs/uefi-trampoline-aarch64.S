/* Stack-switch trampoline for the UEFI stub, aarch64.
 *
 * Entered from the stub's C code under AAPCS: x0 = own stack
 * top, x1 = payload base, x2 = bootinfo pointer.  Saves the
 * firmware context, switches to the stub's own stack, masks
 * D/A/I/F (the -kernel variant likewise enters its payload
 * with DAIF masked) and calls the payload base with the
 * bootinfo as the first argument.  The payload's result in
 * w0 is the trampoline's result.
 *
 * The saved frame stands on the stub's own stack, not on
 * the firmware's.  A payload may run a service beside it
 * that snapshots the machine and later restores the
 * snapshot: the restore rewrites the service partition's
 * RAM wholesale, the firmware's stack included, before
 * this function's continuation runs - round 237 measured
 * the restore zeroing a frame saved there (the pops loaded
 * zeros, the return jumped to address 0).  The stub's own
 * stack stands outside the service partition, so the
 * frame survives a restore; the firmware stack pointer is
 * carried in the frame as a value, and the stub's C
 * continuation past this return consumes nothing else a
 * restore could have rewritten.
 */
    .text
    .globl uefi_enter
uefi_enter:
    mov x9, sp              /* firmware stack pointer, as a value */
    mov sp, x0              /* own stack (16-byte aligned top) */
    msr daifset, #0xf
    stp x29, x30, [sp, #-16]!
    stp x19, x20, [sp, #-16]!
    stp x21, x22, [sp, #-16]!
    stp x23, x24, [sp, #-16]!
    stp x25, x26, [sp, #-16]!
    stp x27, x28, [sp, #-16]!
    str x9, [sp, #-16]!
    mov x0, x2              /* payload arg 0 = bootinfo */
    blr x1
    ldr x9, [sp], #16
    ldp x27, x28, [sp], #16
    ldp x25, x26, [sp], #16
    ldp x23, x24, [sp], #16
    ldp x21, x22, [sp], #16
    ldp x19, x20, [sp], #16
    ldp x29, x30, [sp], #16
    mov sp, x9
    ret
