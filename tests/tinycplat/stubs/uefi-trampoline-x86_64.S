/* Stack-switch trampoline for the UEFI stub, x86_64.
 *
 * Entered from the stub's C code under the UEFI (MS x64)
 * calling convention: rcx = own stack top, rdx = payload
 * base, r8 = bootinfo pointer.  Saves the firmware context,
 * switches to the stub's own stack, masks interrupts (the
 * BIOS variant likewise enters its payload with IF clear)
 * and calls the payload base the way a function is called in
 * the System V convention the flat image is compiled for -
 * first argument in rdi.  The payload's result in eax is the
 * trampoline's result.
 *
 * The saved frame stands on the stub's own stack, not on
 * the firmware's.  A payload may run a service beside it
 * that snapshots the machine and later restores the
 * snapshot: the restore rewrites the service partition's
 * RAM wholesale, the firmware's stack included, before
 * this function's continuation runs - the aarch64 seat
 * measured the restore zeroing a frame saved there (the
 * pops loaded zeros, the return jumped to address 0).  The
 * stub's own stack stands outside the service partition,
 * so the frame survives a restore; the firmware stack
 * pointer is carried in the frame as a value, and the
 * stub's C continuation past this return consumes nothing
 * else a restore could have rewritten.  The one alignment
 * slot below the saves keeps the payload entry's stack
 * alignment the one the previous shape gave it.
 */
    .text
    .globl uefi_enter
uefi_enter:
    mov %rsp, %r10          /* firmware stack pointer, as a value */
    mov %rcx, %rsp          /* own stack (16-byte aligned top) */
    push %rbx
    push %rbp
    push %rsi
    push %rdi
    push %r12
    push %r13
    push %r14
    push %r15
    push %r10
    sub $8, %rsp            /* payload entry alignment, see above */
    mov %r8, %rdi           /* payload arg 0 = bootinfo */
    cli
    call *%rdx
    add $8, %rsp
    pop %r10
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rdi
    pop %rsi
    pop %rbp
    pop %rbx
    mov %r10, %rsp
    ret
