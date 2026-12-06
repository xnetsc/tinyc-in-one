/* tinycvirt x86_64: the SVM instruction wrappers for the
 * AMD face (tinycvirt-sev.h).
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * The instructions are emitted as byte encodings with the
 * mnemonic annotated, the same convention as the VMX ops
 * file: the operand forms are fixed, and this keeps the
 * encodings exact regardless of assembler mnemonic coverage.
 *
 * Encodings (AMD APM, SVM instruction reference):
 *   VMRUN    0F 01 D8        (RAX = VMCB physical address)
 *   VMLOAD   0F 01 DA
 *   VMSAVE   0F 01 DB
 *   STGI     0F 01 DC
 *   CLGI     0F 01 DD
 *   VMMCALL  0F 01 D9
 *   RMPUPDATE F3 0F AE F0    (RAX = descriptor address)
 *   PVALIDATE F2 0F 01 FF    (RAX = GPA, RCX = page size,
 *                             RDX = validate)
 * The simple wrappers take the address in RDI (System V) and
 * move it to RAX.  RMPUPDATE and PVALIDATE return their
 * result code in RAX; a set carry flag means the update was
 * not performed, which the wrappers translate to
 * TINYCVIRT_E_AGAIN, per the header contract.
 */

    .text

    .globl tinycvirt_amd_vmrun
tinycvirt_amd_vmrun:
    movq %rdi, %rax
    .byte 0x0F, 0x01, 0xD8        /* vmrun */
    ret

    .globl tinycvirt_amd_vmload
tinycvirt_amd_vmload:
    movq %rdi, %rax
    .byte 0x0F, 0x01, 0xDA        /* vmload */
    ret

    .globl tinycvirt_amd_vmsave
tinycvirt_amd_vmsave:
    movq %rdi, %rax
    .byte 0x0F, 0x01, 0xDB        /* vmsave */
    ret

    .globl tinycvirt_amd_stgi
tinycvirt_amd_stgi:
    .byte 0x0F, 0x01, 0xDC        /* stgi */
    ret

    .globl tinycvirt_amd_clgi
tinycvirt_amd_clgi:
    .byte 0x0F, 0x01, 0xDD        /* clgi */
    ret

    .globl tinycvirt_amd_vmmcall
tinycvirt_amd_vmmcall:
    .byte 0x0F, 0x01, 0xD9        /* vmmcall */
    ret

/* int tinycvirt_amd_rmpupdate(uint64_t desc_pa)
 * Returns the instruction's result code in RAX (0 =
 * updated), or TINYCVIRT_E_AGAIN (-6) when CF reports the
 * update was not performed. */
    .globl tinycvirt_amd_rmpupdate
tinycvirt_amd_rmpupdate:
    movq %rdi, %rax
    .byte 0xF3, 0x0F, 0xAE, 0xF0  /* rmpupdate */
    jc 1f
    ret                           /* RAX = result code */
1:
    movq $-6, %rax                /* TINYCVIRT_E_AGAIN */
    ret

/* int tinycvirt_amd_pvalidate(uint64_t gpa, int rmp_psize,
 *                             int validate)
 * RAX = GPA (from RDI), RCX = page size (from RSI), RDX =
 * validate (already in place).  Returns RAX (0 = done) or
 * TINYCVIRT_E_AGAIN (-6) when CF reports no update. */
    .globl tinycvirt_amd_pvalidate
tinycvirt_amd_pvalidate:
    movq %rdi, %rax
    movq %rsi, %rcx
    .byte 0xF2, 0x0F, 0x01, 0xFF  /* pvalidate */
    jc 1f
    ret                           /* RAX = result code */
1:
    movq $-6, %rax                /* TINYCVIRT_E_AGAIN */
    ret
