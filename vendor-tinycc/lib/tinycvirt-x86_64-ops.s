/* tinycvirt x86_64: the VMX instructions and the VM-exit glue.
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * The VMX instruction set is emitted as byte encodings with the
 * mnemonic annotated: the operand forms used here are fixed,
 * and this keeps the encodings exact regardless of assembler
 * mnemonic coverage.  Every VMX wrapper leaves the instruction
 * status in the flags and calls the shared status tail, which
 * converts CF/ZF into the layer's status codes (0 ok,
 * 1 VMfailValid, 2 VMfailInvalid).
 *
 * The guest transfer pair:
 *   __tinycvirt_x86_enter(vcpu) saves the host context into
 *   the vCPU object (host flags, callee-saved registers, stack
 *   pointer), loads the guest GPRs out of it and executes
 *   vmlaunch (first time) or vmresume.  A VM-exit lands on
 *   __tinycvirt_x86_exit_glue - the VMCS host RIP - with the
 *   stack pointer the VMCS host RSP names (the vCPU's own
 *   landing pad, which the glue never actually pushes on); the
 *   glue stores the guest GPRs into the vCPU object, restores
 *   the saved host context and returns 0 to the C run loop.
 *   A failed launch falls through in place and returns the
 *   instruction status instead.
 *
 * vCPU object offsets the glue relies on (tinycvirt.h):
 *   regs  @ 0    (r15 @0 ... rax @112, see the header order)
 *   host_rsp @ 120, launched @ 128.
 */

    .text

/* shared status tail: entered by call right after a VMX
 * instruction (call does not disturb the flags); converts
 * CF/ZF into eax (0 ok, 1 VMfailValid, 2 VMfailInvalid),
 * clobbers rdx. */
__tinycvirt_x86_vmx_status:
    .byte 0x9C              /* pushfq */
    pop %rdx
    xor %eax, %eax
    test $1, %rdx           /* CF: VMfailInvalid */
    jnz vmx_status_cf
    test $64, %rdx          /* ZF: VMfailValid */
    jz vmx_status_done
    mov $1, %eax
    jmp vmx_status_done
vmx_status_cf:
    mov $2, %eax
vmx_status_done:
    ret

/* --- VMX instructions, one C function each --- */

    .globl tinycvirt_x86_vmxon
tinycvirt_x86_vmxon:        /* (u64 pa) */
    push %rdi
    .byte 0xF3, 0x0F, 0xC7, 0x34, 0x24  /* vmxon (%rsp) */
    call __tinycvirt_x86_vmx_status
    add $8, %rsp
    ret

    .globl tinycvirt_x86_vmxoff
tinycvirt_x86_vmxoff:
    .byte 0x0F, 0x01, 0xC4  /* vmxoff */
    call __tinycvirt_x86_vmx_status
    ret

    .globl tinycvirt_x86_vmclear
tinycvirt_x86_vmclear:      /* (u64 pa) */
    push %rdi
    .byte 0x66, 0x0F, 0xC7, 0x34, 0x24  /* vmclear (%rsp) */
    call __tinycvirt_x86_vmx_status
    add $8, %rsp
    ret

    .globl tinycvirt_x86_vmptrld
tinycvirt_x86_vmptrld:      /* (u64 pa) */
    push %rdi
    .byte 0x0F, 0xC7, 0x34, 0x24        /* vmptrld (%rsp) */
    call __tinycvirt_x86_vmx_status
    add $8, %rsp
    ret

    .globl tinycvirt_x86_vmptrst
tinycvirt_x86_vmptrst:      /* () -> u64 pa */
    sub $8, %rsp
    .byte 0x0F, 0xC7, 0x3C, 0x24        /* vmptrst (%rsp) */
    pop %rax
    ret

    .globl tinycvirt_x86_vmread
tinycvirt_x86_vmread:       /* (field rdi, status* rsi) */
    mov %rsi, %r8
    mov %rdi, %rcx          /* field encoding: the reg operand */
    .byte 0x0F, 0x78, 0xC8  /* vmread %rcx, %rax: value -> rax */
    .byte 0x9C              /* pushfq (before anything moves) */
    pop %rdx
    xor %ecx, %ecx          /* the value read is already in rax */
    test $1, %rdx
    jnz vmread_cf
    test $64, %rdx
    jz vmread_store
    mov $1, %ecx
    jmp vmread_store
vmread_cf:
    mov $2, %ecx
vmread_store:
    test %r8, %r8
    jz vmread_done
    mov %ecx, (%r8)
vmread_done:
    ret

    .globl tinycvirt_x86_vmwrite
tinycvirt_x86_vmwrite:      /* (field rdi, value rsi) */
    mov %rdi, %rax
    mov %rsi, %rcx
    .byte 0x0F, 0x79, 0xC8  /* vmwrite %rcx, %rax */
    call __tinycvirt_x86_vmx_status
    ret

    .globl tinycvirt_x86_invept
tinycvirt_x86_invept:       /* (type edi, eptp rsi, gpa rdx) */
    sub $16, %rsp
    mov %rsi, (%rsp)
    mov %rdx, 8(%rsp)
    mov %edi, %ecx
    .byte 0x66, 0x0F, 0x38, 0x80, 0x0C, 0x24  /* invept %rcx, (%rsp) */
    call __tinycvirt_x86_vmx_status
    add $16, %rsp
    ret

    .globl tinycvirt_x86_invvpid
tinycvirt_x86_invvpid:      /* (type edi, vpid esi, gla rdx) */
    sub $16, %rsp
    movq $0, (%rsp)
    mov %si, (%rsp)         /* vpid, low 16 bits */
    mov %rdx, 8(%rsp)
    mov %edi, %ecx
    .byte 0x66, 0x0F, 0x38, 0x81, 0x0C, 0x24  /* invvpid %rcx, (%rsp) */
    call __tinycvirt_x86_vmx_status
    add $16, %rsp
    ret

/* --- segment reads the C side cannot do --- */

    .globl __tinycvirt_x86_read_cs
__tinycvirt_x86_read_cs:
    mov %cs, %eax
    ret
    .globl __tinycvirt_x86_read_ss
__tinycvirt_x86_read_ss:
    mov %ss, %eax
    ret
    .globl __tinycvirt_x86_read_ds
__tinycvirt_x86_read_ds:
    mov %ds, %eax
    ret
    .globl __tinycvirt_x86_read_es
__tinycvirt_x86_read_es:
    mov %es, %eax
    ret
    .globl __tinycvirt_x86_read_fs
__tinycvirt_x86_read_fs:
    mov %fs, %eax
    ret
    .globl __tinycvirt_x86_read_gs
__tinycvirt_x86_read_gs:
    mov %gs, %eax
    ret
    .globl __tinycvirt_x86_read_tr
__tinycvirt_x86_read_tr:
    .byte 0x0F, 0x00, 0xD8  /* str %ax */
    movzwq %ax, %rax
    ret
    .globl __tinycvirt_x86_read_ldtr
__tinycvirt_x86_read_ldtr:
    .byte 0x0F, 0x00, 0xC0  /* sldt %ax */
    movzwq %ax, %rax
    ret

/* Reload the segment registers after a new GDT is in place:
 * data segments from data_sel, the task register from tr_sel,
 * and CS from code_sel through a far return.
 * (code edi, data esi, tr edx) */
    .globl __tinycvirt_x86_reload_segments
__tinycvirt_x86_reload_segments:
    mov %esi, %ds
    mov %esi, %es
    mov %esi, %ss
    mov %esi, %fs
    mov %esi, %gs
    .byte 0x0F, 0x00, 0xDA  /* ltr %dx */
    push %rdi              /* code selector */
    lea reload_cs_done(%rip), %rax
    push %rax
    .byte 0x48, 0xCB       /* lretq */
reload_cs_done:
    ret

/* --- the guest transfer pair --- */

    .globl __tinycvirt_x86_exit_glue_addr
__tinycvirt_x86_exit_glue_addr:
    lea __tinycvirt_x86_exit_glue(%rip), %rax
    ret

    .globl __tinycvirt_x86_enter
__tinycvirt_x86_enter:      /* (vcpu rdi) -> status */
    .byte 0x9C              /* pushfq: host flags join the context */
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    push %rdi               /* vcpu, discarded on the way back */
    mov %rsp, 120(%rdi)     /* host_rsp */
    mov %rdi, __tinycvirt_x86_current(%rip)
    cmpq $0, 128(%rdi)      /* launched? */
    jne enter_resume
    call enter_load         /* load guest regs, rdi last */
    .byte 0x0F, 0x01, 0xC2  /* vmlaunch */
    jmp enter_failed
enter_resume:
    call enter_load
    .byte 0x0F, 0x01, 0xC3  /* vmresume */
enter_failed:
    /* launch failed: capture status, restore, return it */
    .byte 0x9C
    pop %rax
    mov %rax, __tinycvirt_x86_scratch(%rip)
    mov __tinycvirt_x86_current(%rip), %rcx
    mov 120(%rcx), %rsp
    pop %rcx                /* the saved vcpu slot */
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    .byte 0x9D              /* popfq */
    mov __tinycvirt_x86_scratch(%rip), %rdx
    xor %eax, %eax
    test $1, %rdx
    jnz enter_fail_cf
    test $64, %rdx
    jz enter_fail_done
    mov $1, %eax
    jmp enter_fail_done
enter_fail_cf:
    mov $2, %eax
enter_fail_done:
    ret

/* register load block, entered with vcpu in rdi, returns with
 * a plain ret (the launch instruction follows in the caller) */
enter_load:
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
    mov 112(%rdi), %rax
    mov 64(%rdi), %rdi
    ret

    .globl __tinycvirt_x86_exit_glue
__tinycvirt_x86_exit_glue:
    mov %rax, __tinycvirt_x86_scratch(%rip)
    mov __tinycvirt_x86_current(%rip), %rax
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
    mov __tinycvirt_x86_scratch(%rip), %rcx
    mov %rcx, 112(%rax)     /* guest rax */
    mov 120(%rax), %rsp     /* saved host stack */
    pop %rcx                /* the saved vcpu slot */
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    .byte 0x9D              /* popfq: host flags back */
    xor %eax, %eax          /* 0 = exit captured */
    ret

    .bss
    .align 8
    .globl __tinycvirt_x86_current
__tinycvirt_x86_current:
    .skip 8
__tinycvirt_x86_scratch:
    .skip 8
