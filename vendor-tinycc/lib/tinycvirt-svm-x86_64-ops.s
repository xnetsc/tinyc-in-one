/* tinycvirt x86_64: the SVM guest transfer glue for the
 * unified face's AMD backend (tinycvirt-svm-x86_64.c).
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * The SVM instructions are emitted as byte encodings with
 * the mnemonic annotated, the same convention as the other
 * ops files.
 *
 * __tinycvirt_x86_svm_enter(vcpu) mirrors the VMX enter: it
 * saves the host context into the vCPU object, loads the
 * guest GPRs out of it and runs the guest.  The state split
 * differs from VMX, and the glue follows the architecture's
 * own division:
 *
 *   - RAX, RSP, RIP, RFLAGS, the segments and the control
 *     registers are VMRUN's: it loads them from the VMCB
 *     save area and writes the guest's back there on
 *     #VMEXIT, parking the host's in the host save area
 *     (VM_HSAVE_PA, set by vm_create).  The glue never
 *     touches them.
 *   - The remaining GPRs are the glue's: stored into the
 *     vCPU object on exit, loaded from it on entry, in the
 *     regs struct's order (the same order the VMX glue
 *     uses).
 *   - The state VMLOAD/VMSAVE exchange - FS/GS, TR, LDTR
 *     and the syscall MSRs - is swapped explicitly around
 *     VMRUN, against the SVM TU's host VMCB page: park the
 *     host's, load the guest's, and reverse on the way out,
 *     so the host's values (a kernel's per-CPU GS base, for
 *     one) survive a guest run untouched.
 *   - GIF: CLGI covers the transition window; VMRUN sets
 *     GIF for the guest's own execution and #VMEXIT clears
 *     it; STGI re-enables host interrupt delivery after the
 *     state is back.
 *
 * vCPU object offsets the glue relies on (tinycvirt.h):
 *   regs  @ 0    (r15 @0 ... rax @112, see the header order)
 *   host_rsp @ 120, vmcs_pa @ 144 (the VMCB page here).
 *
 * Encodings (AMD APM, SVM instruction reference):
 *   VMRUN   0F 01 D8        VMLOAD  0F 01 DA
 *   VMSAVE  0F 01 DB        STGI    0F 01 DC
 *   CLGI    0F 01 DD
 */

    .text

    .globl __tinycvirt_x86_svm_enter
__tinycvirt_x86_svm_enter:    /* (vcpu rdi) */
    .byte 0x9C              /* pushfq: host flags join the context */
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    push %rdi               /* vcpu, discarded on the way back */
    mov %rsp, 120(%rdi)     /* host_rsp */
    mov %rdi, __tinycvirt_x86_svm_current(%rip)

    /* park the host's VMLOAD/VMSAVE state */
    mov __tinycvirt_x86_svm_host_vmcb_pa(%rip), %rax
    .byte 0x0F, 0x01, 0xDB  /* vmsave */
    /* load the guest GPRs (all but rax, VMRUN's own) */
    mov 0(%rdi), %r15
    mov 8(%rdi), %r14
    mov 16(%rdi), %r13
    mov 24(%rdi), %r12
    mov 32(%rdi), %r11
    mov 40(%rdi), %r10
    mov 48(%rdi), %r9
    mov 56(%rdi), %r8
    mov 72(%rdi), %rsi
    mov 80(%rdi), %rbp
    mov 88(%rdi), %rbx
    mov 96(%rdi), %rdx
    mov 104(%rdi), %rcx
    mov 144(%rdi), %rax     /* VMCB physical address */
    mov 64(%rdi), %rdi
    .byte 0x0F, 0x01, 0xDA  /* vmload */
    .byte 0x0F, 0x01, 0xDD  /* clgi */
    .byte 0x0F, 0x01, 0xD8  /* vmrun */
    /* #VMEXIT: guest GPRs are live in the registers (rax is
     * the VMCB address again - VMRUN restored the host's),
     * the guest's rax/rsp/rip are in the VMCB save area */
    mov __tinycvirt_x86_svm_current(%rip), %rax
    mov %r15, 0(%rax)
    mov %r14, 8(%rax)
    mov %r13, 16(%rax)
    mov %r12, 24(%rax)
    mov %r11, 32(%rax)
    mov %r10, 40(%rax)
    mov %r9, 48(%rax)
    mov %r8, 56(%rax)
    mov %rdi, 64(%rax)
    mov %rsi, 72(%rax)
    mov %rbp, 80(%rax)
    mov %rbx, 88(%rax)
    mov %rdx, 96(%rax)
    mov %rcx, 104(%rax)
    /* swap the VMLOAD/VMSAVE state back: park the guest's
     * into its VMCB, restore the host's */
    mov 144(%rax), %rax     /* VMCB physical address */
    .byte 0x0F, 0x01, 0xDB  /* vmsave */
    mov __tinycvirt_x86_svm_host_vmcb_pa(%rip), %rax
    .byte 0x0F, 0x01, 0xDA  /* vmload */
    .byte 0x0F, 0x01, 0xDC  /* stgi */
    mov __tinycvirt_x86_svm_current(%rip), %rax
    mov 120(%rax), %rsp     /* saved host stack */
    pop %rcx                /* the saved vcpu slot */
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    .byte 0x9D              /* popfq: host flags back */
    xor %eax, %eax          /* VMRUN has no failure status */
    ret

    .bss
    .align 8
    .globl __tinycvirt_x86_svm_current
__tinycvirt_x86_svm_current:
    .skip 8
