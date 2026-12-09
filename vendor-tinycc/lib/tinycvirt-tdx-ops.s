/* tinycvirt x86_64: the SEAMCALL wrapper for the Intel TDX
 * face (tinycvirt-tdx.h).
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * The instruction is emitted as a byte encoding with the
 * mnemonic annotated, the same convention as the SVM ops
 * file.
 *
 * Encoding (Intel SDM, TDX instruction reference):
 *   SEAMCALL  66 0F 01 CF   (RAX = leaf, RCX/RDX/R8/R9/R10/R11
 *                            operands in and out, RAX = status)
 *
 * The wrapper takes the System V arguments of
 * tinycvirt_tdx_seamcall_hw(uint32_t leaf,
 *                           struct tinycvirt_tdx_args *args,
 *                           uint64_t *status):
 * leaf in EDI, args in RSI, status in RDX.  The operand
 * registers are loaded from the args struct (rcx at 0, rdx
 * at 8, r8 at 16, r9 at 24, r10 at 32, r11 at 40), the leaf
 * goes to RAX, and after the call the output registers are
 * stored back and RAX lands in *status.
 *
 * A set carry flag after SEAMCALL is the architected
 * VMfailInvalid condition - SEAM firmware not loaded (or
 * the P-SEAMLDR busy): the wrapper substitutes the status
 * word the Linux host code synthesizes for it,
 * 0x8000FF00FFFF0000, so callers see one status vocabulary.
 * Callee-saved registers are pushed around the call: the
 * module's preservation contract covers them, and the push
 * set keeps that from mattering here.
 *
 * Executing SEAMCALL outside VMX root operation with a
 * module in place faults; this wrapper is reached only
 * behind the face's gates (see the header).
 */

    .text

    .globl tinycvirt_tdx_seamcall_hw
tinycvirt_tdx_seamcall_hw:
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    movq %rsi, %r12             /* r12 = args */
    movq %rdx, %r13             /* r13 = status out */
    movl %edi, %ebx             /* ebx = leaf */
    movq 0(%r12), %rcx
    movq 8(%r12), %rdx
    movq 16(%r12), %r8
    movq 24(%r12), %r9
    movq 32(%r12), %r10
    movq 40(%r12), %r11
    movl %ebx, %eax
    .byte 0x66, 0x0F, 0x01, 0xCF  /* seamcall */
    jc 1f
    movq %rax, 0(%r13)
    movq %rcx, 0(%r12)
    movq %rdx, 8(%r12)
    movq %r8, 16(%r12)
    movq %r9, 24(%r12)
    movq %r10, 32(%r12)
    movq %r11, 40(%r12)
    xorl %eax, %eax
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    ret
1:  /* VMfailInvalid: synthesize the status word
     * 0x8000FF00FFFF0000, composed in two halves (this
     * assembler has no movabs) */
    movl $0x8000FF00, %eax
    shlq $32, %rax
    movl $0xFFFF0000, %edx
    orq %rdx, %rax
    movq %rax, 0(%r13)
    xorl %eax, %eax
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    ret
