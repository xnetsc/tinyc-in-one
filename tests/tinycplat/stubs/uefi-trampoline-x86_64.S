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
 */
    .text
    .globl uefi_enter
uefi_enter:
    push %rbx
    push %rbp
    push %rsi
    push %rdi
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp, %rbx          /* firmware stack, below the saves */
    mov %rcx, %rsp          /* own stack (16-byte aligned top) */
    mov %r8, %rdi           /* payload arg 0 = bootinfo */
    cli
    call *%rdx
    mov %rbx, %rsp
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rdi
    pop %rsi
    pop %rbp
    pop %rbx
    ret
