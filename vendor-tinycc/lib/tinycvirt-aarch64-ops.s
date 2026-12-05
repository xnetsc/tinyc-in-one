/* tinycvirt aarch64: the EL2 / EL3 register file, the SMC and
 * HVC instructions, and the guest-entry helper.
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * TCC's assembler names only FPCR/FPSR for mrs/msr, so system
 * registers are accessed through their instruction encodings,
 * emitted with .long (the convention of tinycplat-aarch64-ops.s);
 * each word is annotated with the mnemonic it encodes.
 * Read accessors leave the value in x0; write accessors take
 * it in x0.  The current vCPU pointer travels in TPIDR_EL2,
 * the hypervisor-private register: __tinycvirt_a64_enter
 * plants it there and the vector glue reads it back, so no
 * guest-visible state carries it.
 */

    .text

/* --- EL2 registers --- */

    .globl tinycvirt_a64_hcr_el2_read
tinycvirt_a64_hcr_el2_read:
    .long 0xD53C1100        /* mrs x0, hcr_el2 */
    ret
    .globl tinycvirt_a64_hcr_el2_write
tinycvirt_a64_hcr_el2_write:
    .long 0xD51C1100        /* msr hcr_el2, x0 */
    ret
    .globl tinycvirt_a64_vtcr_el2_read
tinycvirt_a64_vtcr_el2_read:
    .long 0xD53C2140        /* mrs x0, vtcr_el2 */
    ret
    .globl tinycvirt_a64_vtcr_el2_write
tinycvirt_a64_vtcr_el2_write:
    .long 0xD51C2140        /* msr vtcr_el2, x0 */
    ret
    .globl tinycvirt_a64_vttbr_el2_read
tinycvirt_a64_vttbr_el2_read:
    .long 0xD53C2100        /* mrs x0, vttbr_el2 */
    ret
    .globl tinycvirt_a64_vttbr_el2_write
tinycvirt_a64_vttbr_el2_write:
    .long 0xD51C2100        /* msr vttbr_el2, x0 */
    ret
    .globl tinycvirt_a64_elr_el2_read
tinycvirt_a64_elr_el2_read:
    .long 0xD53C4020        /* mrs x0, elr_el2 */
    ret
    .globl tinycvirt_a64_elr_el2_write
tinycvirt_a64_elr_el2_write:
    .long 0xD51C4020        /* msr elr_el2, x0 */
    ret
    .globl tinycvirt_a64_spsr_el2_read
tinycvirt_a64_spsr_el2_read:
    .long 0xD53C4000        /* mrs x0, spsr_el2 */
    ret
    .globl tinycvirt_a64_spsr_el2_write
tinycvirt_a64_spsr_el2_write:
    .long 0xD51C4000        /* msr spsr_el2, x0 */
    ret
    .globl tinycvirt_a64_esr_el2_read
tinycvirt_a64_esr_el2_read:
    .long 0xD53C5200        /* mrs x0, esr_el2 */
    ret
    .globl tinycvirt_a64_far_el2_read
tinycvirt_a64_far_el2_read:
    .long 0xD53C6000        /* mrs x0, far_el2 */
    ret
    .globl tinycvirt_a64_hpfar_el2_read
tinycvirt_a64_hpfar_el2_read:
    .long 0xD53C6080        /* mrs x0, hpfar_el2 */
    ret
    .globl tinycvirt_a64_vbar_el2_read
tinycvirt_a64_vbar_el2_read:
    .long 0xD53CC000        /* mrs x0, vbar_el2 */
    ret
    .globl tinycvirt_a64_vbar_el2_write
tinycvirt_a64_vbar_el2_write:
    .long 0xD51CC000        /* msr vbar_el2, x0 */
    ret

/* --- guest EL1 registers, written by the hypervisor --- */

    .globl tinycvirt_a64_sp_el1_write
tinycvirt_a64_sp_el1_write:
    .long 0xD51C4100        /* msr sp_el1, x0 */
    ret
    .globl tinycvirt_a64_elr_el1_write
tinycvirt_a64_elr_el1_write:
    .long 0xD5184020        /* msr elr_el1, x0 */
    ret
    .globl tinycvirt_a64_spsr_el1_write
tinycvirt_a64_spsr_el1_write:
    .long 0xD5184000        /* msr spsr_el1, x0 */
    ret
    .globl tinycvirt_a64_esr_el1_write
tinycvirt_a64_esr_el1_write:
    .long 0xD5185200        /* msr esr_el1, x0 */
    ret
    .globl tinycvirt_a64_far_el1_write
tinycvirt_a64_far_el1_write:
    .long 0xD5186000        /* msr far_el1, x0 */
    ret

/* --- stage-2 TLB maintenance --- */

    .globl tinycvirt_a64_tlbi_stage2_all
tinycvirt_a64_tlbi_stage2_all:
    .long 0xD5033F9F        /* dsb sy */
    .long 0xD50C87DF        /* tlbi vmalls12e1 */
    .long 0xD5033F9F        /* dsb sy */
    .long 0xD5033FDF        /* isb */
    ret

    .globl tinycvirt_a64_tlbi_stage2_ipa
tinycvirt_a64_tlbi_stage2_ipa:  /* (ipa in x0) */
    lsr x0, x0, #12         /* the operand is IPA[47:12] */
    .long 0xD50C8420        /* tlbi ipas2e1is, x0 */
    .long 0xD5033F9F        /* dsb sy */
    .long 0xD5033FDF        /* isb */
    ret

/* --- EL3 monitor registers (layer 1 for the monitor side) --- */

    .globl tinycvirt_a64_scr_el3_read
tinycvirt_a64_scr_el3_read:
    .long 0xD53E1100        /* mrs x0, scr_el3 */
    ret
    .globl tinycvirt_a64_scr_el3_write
tinycvirt_a64_scr_el3_write:
    .long 0xD51E1100        /* msr scr_el3, x0 */
    ret
    .globl tinycvirt_a64_vbar_el3_read
tinycvirt_a64_vbar_el3_read:
    .long 0xD53EC000        /* mrs x0, vbar_el3 */
    ret
    .globl tinycvirt_a64_vbar_el3_write
tinycvirt_a64_vbar_el3_write:
    .long 0xD51EC000        /* msr vbar_el3, x0 */
    ret
    .globl tinycvirt_a64_elr_el3_read
tinycvirt_a64_elr_el3_read:
    .long 0xD53E4020        /* mrs x0, elr_el3 */
    ret
    .globl tinycvirt_a64_spsr_el3_read
tinycvirt_a64_spsr_el3_read:
    .long 0xD53E4000        /* mrs x0, spsr_el3 */
    ret
    .globl tinycvirt_a64_esr_el3_read
tinycvirt_a64_esr_el3_read:
    .long 0xD53E5200        /* mrs x0, esr_el3 */
    ret

/* --- the SMC / HVC instructions as function calls --- */
/* x0 = struct tinycvirt_a64_smc_args*: x[0..7] out and back */

    .globl tinycvirt_a64_smc_call
tinycvirt_a64_smc_call:
    sub sp, sp, #16
    stp x19, x30, [sp, #0]
    mov x19, x0
    ldp x0, x1, [x19, #0]
    ldp x2, x3, [x19, #16]
    ldp x4, x5, [x19, #32]
    ldp x6, x7, [x19, #48]
    .long 0xD4000003        /* smc #0 */
    stp x0, x1, [x19, #0]
    stp x2, x3, [x19, #16]
    stp x4, x5, [x19, #32]
    stp x6, x7, [x19, #48]
    ldp x19, x30, [sp, #0]
    add sp, sp, #16
    ret

    .globl tinycvirt_a64_hvc_call
tinycvirt_a64_hvc_call:
    sub sp, sp, #16
    stp x19, x30, [sp, #0]
    mov x19, x0
    ldp x0, x1, [x19, #0]
    ldp x2, x3, [x19, #16]
    ldp x4, x5, [x19, #32]
    ldp x6, x7, [x19, #48]
    .long 0xD4000002        /* hvc #0 */
    stp x0, x1, [x19, #0]
    stp x2, x3, [x19, #16]
    stp x4, x5, [x19, #32]
    stp x6, x7, [x19, #48]
    ldp x19, x30, [sp, #0]
    add sp, sp, #16
    ret

/* --- guest entry ------------------------------------------------
 * __tinycvirt_a64_enter(vcpu): save the host callee-saved set
 * (its address is kept in vcpu->host_sp for the exit glue),
 * plant the vcpu in TPIDR_EL2, load the guest state out of
 * the vcpu object and eret into the guest.  Returns when the
 * exit glue has restored the host context (always 0).
 * vcpu offsets: regs x[n] @ n*8, sp @ 248, pc @ 256,
 * spsr @ 264, host_sp @ 272. */
    .globl __tinycvirt_a64_enter
__tinycvirt_a64_enter:
    sub sp, sp, #96
    stp x19, x20, [sp, #0]
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]
    mov x9, sp
    str x9, [x0, #272]      /* host_sp */
    .long 0xD51CD040        /* msr tpidr_el2, x0 */
    ldr x9, [x0, #248]
    .long 0xD51C4109        /* msr sp_el1, x9 */
    ldr x9, [x0, #256]
    .long 0xD51C4029        /* msr elr_el2, x9 */
    ldr x9, [x0, #264]
    .long 0xD51C4009        /* msr spsr_el2, x9 */
    /* SP_EL2 deliberately stays at the saved frame while the
     * guest runs: exception entry pushes onto SP_EL2, and the
     * first push would land exactly on this frame's x29/x30
     * slot if SP_EL2 were first restored to the caller's value.
     * The exit glue reloads sp from vcpu->host_sp itself. */
    ldp x1, x2, [x0, #8]
    ldp x3, x4, [x0, #24]
    ldp x5, x6, [x0, #40]
    ldp x7, x8, [x0, #56]
    ldp x9, x10, [x0, #72]
    ldp x11, x12, [x0, #88]
    ldp x13, x14, [x0, #104]
    ldp x15, x16, [x0, #120]
    ldp x17, x18, [x0, #136]
    ldp x19, x20, [x0, #152]
    ldp x21, x22, [x0, #168]
    ldp x23, x24, [x0, #184]
    ldp x25, x26, [x0, #200]
    ldp x27, x28, [x0, #216]
    ldp x29, x30, [x0, #232]
    ldr x0, [x0, #0]
    .long 0xD69F03E0        /* eret */
