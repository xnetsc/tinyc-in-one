/*
 * tinycsec-aarch64-ops.s - the assembly floor of the secure-world
 * surface: one named accessor per EL1 system register (the world
 * register file the monitor switches), and the synchronous entry
 * the monitor uses to call into a world and resume when the world
 * reports back.
 *
 * The register instructions are .long encodings, the house style
 * for system registers (tinycvirt-aarch64-ops.s): MRS x0, <reg>
 * and MSR <reg>, x0 with the architectural encodings, verified
 * against the Arm toolchain's assembler.
 *
 * Frame offsets are struct tinycvirt_a64_smc_frame's: x[31] at 0,
 * sp at 248, elr at 256, spsr at 264, world at 280.
 */
    .text

/* --- the EL1 register file, named ------------------------------ */

    .globl tinycsec_a64_sctlr_el1_read
tinycsec_a64_sctlr_el1_read:
    .long 0xD5381000        /* mrs x0, sctlr_el1 */
    ret
    .globl tinycsec_a64_sctlr_el1_write
tinycsec_a64_sctlr_el1_write:
    .long 0xD5181000        /* msr sctlr_el1, x0 */
    ret
    .globl tinycsec_a64_actlr_el1_read
tinycsec_a64_actlr_el1_read:
    .long 0xD5381020        /* mrs x0, actlr_el1 */
    ret
    .globl tinycsec_a64_actlr_el1_write
tinycsec_a64_actlr_el1_write:
    .long 0xD5181020        /* msr actlr_el1, x0 */
    ret
    .globl tinycsec_a64_cpacr_el1_read
tinycsec_a64_cpacr_el1_read:
    .long 0xD5381040        /* mrs x0, cpacr_el1 */
    ret
    .globl tinycsec_a64_cpacr_el1_write
tinycsec_a64_cpacr_el1_write:
    .long 0xD5181040        /* msr cpacr_el1, x0 */
    ret
    .globl tinycsec_a64_csselr_el1_read
tinycsec_a64_csselr_el1_read:
    .long 0xD53A0000        /* mrs x0, csselr_el1 */
    ret
    .globl tinycsec_a64_csselr_el1_write
tinycsec_a64_csselr_el1_write:
    .long 0xD51A0000        /* msr csselr_el1, x0 */
    ret
    .globl tinycsec_a64_sp_el0_read
tinycsec_a64_sp_el0_read:
    .long 0xD5384100        /* mrs x0, sp_el0 */
    ret
    .globl tinycsec_a64_sp_el0_write
tinycsec_a64_sp_el0_write:
    .long 0xD5184100        /* msr sp_el0, x0 */
    ret
    .globl tinycsec_a64_ttbr0_el1_read
tinycsec_a64_ttbr0_el1_read:
    .long 0xD5382000        /* mrs x0, ttbr0_el1 */
    ret
    .globl tinycsec_a64_ttbr0_el1_write
tinycsec_a64_ttbr0_el1_write:
    .long 0xD5182000        /* msr ttbr0_el1, x0 */
    ret
    .globl tinycsec_a64_ttbr1_el1_read
tinycsec_a64_ttbr1_el1_read:
    .long 0xD5382020        /* mrs x0, ttbr1_el1 */
    ret
    .globl tinycsec_a64_ttbr1_el1_write
tinycsec_a64_ttbr1_el1_write:
    .long 0xD5182020        /* msr ttbr1_el1, x0 */
    ret
    .globl tinycsec_a64_tcr_el1_read
tinycsec_a64_tcr_el1_read:
    .long 0xD5382040        /* mrs x0, tcr_el1 */
    ret
    .globl tinycsec_a64_tcr_el1_write
tinycsec_a64_tcr_el1_write:
    .long 0xD5182040        /* msr tcr_el1, x0 */
    ret
    .globl tinycsec_a64_elr_el1_read
tinycsec_a64_elr_el1_read:
    .long 0xD5384020        /* mrs x0, elr_el1 */
    ret
    .globl tinycsec_a64_elr_el1_write
tinycsec_a64_elr_el1_write:
    .long 0xD5184020        /* msr elr_el1, x0 */
    ret
    .globl tinycsec_a64_spsr_el1_read
tinycsec_a64_spsr_el1_read:
    .long 0xD5384000        /* mrs x0, spsr_el1 */
    ret
    .globl tinycsec_a64_spsr_el1_write
tinycsec_a64_spsr_el1_write:
    .long 0xD5184000        /* msr spsr_el1, x0 */
    ret
    .globl tinycsec_a64_esr_el1_read
tinycsec_a64_esr_el1_read:
    .long 0xD5385200        /* mrs x0, esr_el1 */
    ret
    .globl tinycsec_a64_esr_el1_write
tinycsec_a64_esr_el1_write:
    .long 0xD5185200        /* msr esr_el1, x0 */
    ret
    .globl tinycsec_a64_far_el1_read
tinycsec_a64_far_el1_read:
    .long 0xD5386000        /* mrs x0, far_el1 */
    ret
    .globl tinycsec_a64_far_el1_write
tinycsec_a64_far_el1_write:
    .long 0xD5186000        /* msr far_el1, x0 */
    ret
    .globl tinycsec_a64_mair_el1_read
tinycsec_a64_mair_el1_read:
    .long 0xD538A200        /* mrs x0, mair_el1 */
    ret
    .globl tinycsec_a64_mair_el1_write
tinycsec_a64_mair_el1_write:
    .long 0xD518A200        /* msr mair_el1, x0 */
    ret
    .globl tinycsec_a64_amair_el1_read
tinycsec_a64_amair_el1_read:
    .long 0xD538A300        /* mrs x0, amair_el1 */
    ret
    .globl tinycsec_a64_amair_el1_write
tinycsec_a64_amair_el1_write:
    .long 0xD518A300        /* msr amair_el1, x0 */
    ret
    .globl tinycsec_a64_vbar_el1_read
tinycsec_a64_vbar_el1_read:
    .long 0xD538C000        /* mrs x0, vbar_el1 */
    ret
    .globl tinycsec_a64_vbar_el1_write
tinycsec_a64_vbar_el1_write:
    .long 0xD518C000        /* msr vbar_el1, x0 */
    ret
    .globl tinycsec_a64_contextidr_el1_read
tinycsec_a64_contextidr_el1_read:
    .long 0xD538D020        /* mrs x0, contextidr_el1 */
    ret
    .globl tinycsec_a64_contextidr_el1_write
tinycsec_a64_contextidr_el1_write:
    .long 0xD518D020        /* msr contextidr_el1, x0 */
    ret
    .globl tinycsec_a64_tpidr_el0_read
tinycsec_a64_tpidr_el0_read:
    .long 0xD53BD040        /* mrs x0, tpidr_el0 */
    ret
    .globl tinycsec_a64_tpidr_el0_write
tinycsec_a64_tpidr_el0_write:
    .long 0xD51BD040        /* msr tpidr_el0, x0 */
    ret
    .globl tinycsec_a64_tpidr_el1_read
tinycsec_a64_tpidr_el1_read:
    .long 0xD538D080        /* mrs x0, tpidr_el1 */
    ret
    .globl tinycsec_a64_tpidr_el1_write
tinycsec_a64_tpidr_el1_write:
    .long 0xD518D080        /* msr tpidr_el1, x0 */
    ret
    .globl tinycsec_a64_tpidrro_el0_read
tinycsec_a64_tpidrro_el0_read:
    .long 0xD53BD060        /* mrs x0, tpidrro_el0 */
    ret
    .globl tinycsec_a64_par_el1_read
tinycsec_a64_par_el1_read:
    .long 0xD5387400        /* mrs x0, par_el1 */
    ret
    .globl tinycsec_a64_par_el1_write
tinycsec_a64_par_el1_write:
    .long 0xD5187400        /* msr par_el1, x0 */
    ret
    .globl tinycsec_a64_afsr0_el1_read
tinycsec_a64_afsr0_el1_read:
    .long 0xD5385100        /* mrs x0, afsr0_el1 */
    ret
    .globl tinycsec_a64_afsr0_el1_write
tinycsec_a64_afsr0_el1_write:
    .long 0xD5185100        /* msr afsr0_el1, x0 */
    ret
    .globl tinycsec_a64_afsr1_el1_read
tinycsec_a64_afsr1_el1_read:
    .long 0xD5385120        /* mrs x0, afsr1_el1 */
    ret
    .globl tinycsec_a64_afsr1_el1_write
tinycsec_a64_afsr1_el1_write:
    .long 0xD5185120        /* msr afsr1_el1, x0 */
    ret
    .globl tinycsec_a64_mdscr_el1_read
tinycsec_a64_mdscr_el1_read:
    .long 0xD5300240        /* mrs x0, mdscr_el1 */
    ret
    .globl tinycsec_a64_mdscr_el1_write
tinycsec_a64_mdscr_el1_write:
    .long 0xD5100240        /* msr mdscr_el1, x0 */
    ret
    .globl tinycsec_a64_mdccint_el1_read
tinycsec_a64_mdccint_el1_read:
    .long 0xD5300200        /* mrs x0, mdccint_el1 */
    ret
    .globl tinycsec_a64_mdccint_el1_write
tinycsec_a64_mdccint_el1_write:
    .long 0xD5100200        /* msr mdccint_el1, x0 */
    ret

/* --- the FP/SIMD register file, whole ---------------------------
 * struct tinycsec_a64_fpregs: q[32][2] at offsets 0..511 (low
 * half first), fpcr at 512, fpsr at 520.  Encodings verified
 * against the Arm toolchain's assembler: STP/LDP of a q pair is
 * 0xAD000400 / 0xAD400400 plus (offset/16)<<15 plus Rt2<<10 plus
 * Rt; MRS/MSR of FPCR is 0xD53B4400 / 0xD51B4400 plus Rt, of
 * FPSR 0xD53B4420 / 0xD51B4420 plus Rt.
 */
    .globl tinycsec_a64_fpregs_save
tinycsec_a64_fpregs_save:
    .long 0xAD000400        /* stp q0, q1, [x0, #0] */
    .long 0xAD010C02        /* stp q2, q3, [x0, #32] */
    .long 0xAD021404        /* stp q4, q5, [x0, #64] */
    .long 0xAD031C06        /* stp q6, q7, [x0, #96] */
    .long 0xAD042408        /* stp q8, q9, [x0, #128] */
    .long 0xAD052C0A        /* stp q10, q11, [x0, #160] */
    .long 0xAD06340C        /* stp q12, q13, [x0, #192] */
    .long 0xAD073C0E        /* stp q14, q15, [x0, #224] */
    .long 0xAD084410        /* stp q16, q17, [x0, #256] */
    .long 0xAD094C12        /* stp q18, q19, [x0, #288] */
    .long 0xAD0A5414        /* stp q20, q21, [x0, #320] */
    .long 0xAD0B5C16        /* stp q22, q23, [x0, #352] */
    .long 0xAD0C6418        /* stp q24, q25, [x0, #384] */
    .long 0xAD0D6C1A        /* stp q26, q27, [x0, #416] */
    .long 0xAD0E741C        /* stp q28, q29, [x0, #448] */
    .long 0xAD0F7C1E        /* stp q30, q31, [x0, #480] */
    .long 0xD53B4401        /* mrs x1, fpcr */
    .long 0xF9010001        /* str x1, [x0, #512] */
    .long 0xD53B4422        /* mrs x2, fpsr */
    .long 0xF9010402        /* str x2, [x0, #520] */
    ret
    .globl tinycsec_a64_fpregs_restore
tinycsec_a64_fpregs_restore:
    .long 0xAD400400        /* ldp q0, q1, [x0, #0] */
    .long 0xAD410C02        /* ldp q2, q3, [x0, #32] */
    .long 0xAD421404        /* ldp q4, q5, [x0, #64] */
    .long 0xAD431C06        /* ldp q6, q7, [x0, #96] */
    .long 0xAD442408        /* ldp q8, q9, [x0, #128] */
    .long 0xAD452C0A        /* ldp q10, q11, [x0, #160] */
    .long 0xAD46340C        /* ldp q12, q13, [x0, #192] */
    .long 0xAD473C0E        /* ldp q14, q15, [x0, #224] */
    .long 0xAD484410        /* ldp q16, q17, [x0, #256] */
    .long 0xAD494C12        /* ldp q18, q19, [x0, #288] */
    .long 0xAD4A5414        /* ldp q20, q21, [x0, #320] */
    .long 0xAD4B5C16        /* ldp q22, q23, [x0, #352] */
    .long 0xAD4C6418        /* ldp q24, q25, [x0, #384] */
    .long 0xAD4D6C1A        /* ldp q26, q27, [x0, #416] */
    .long 0xAD4E741C        /* ldp q28, q29, [x0, #448] */
    .long 0xAD4F7C1E        /* ldp q30, q31, [x0, #480] */
    .long 0xF9410001        /* ldr x1, [x0, #512] */
    .long 0xD51B4401        /* msr fpcr, x1 */
    .long 0xF9410402        /* ldr x2, [x0, #520] */
    .long 0xD51B4422        /* msr fpsr, x2 */
    .long 0xD5033FDF        /* isb */
    ret

/* --- synchronous entry -------------------------------------------
 * int tinycsec_sync_enter(ctx=r0, frame=r1, table=r2)
 *
 * Saves the monitor's callee-saved registers and stack pointer
 * into the context (offsets 0..96, the layout the vector glue
 * restores on TINYCSEC_ACTION_SYNC_RETURN), publishes the context
 * in hand-off slot 3, then exception-returns into the world the
 * frame describes.  This function only "returns" through the
 * glue's sync-return path, with x0 = 0.
 */
    .globl tinycsec_sync_enter
tinycsec_sync_enter:
    stp x19, x20, [x0, #0]
    stp x21, x22, [x0, #16]
    stp x23, x24, [x0, #32]
    stp x25, x26, [x0, #48]
    stp x27, x28, [x0, #64]
    stp x29, x30, [x0, #80]
    mov x9, sp
    str x9, [x0, #96]
    str x0, [x2, #24]           /* hand-off slot 3 = this context */
    mov x0, x1                  /* x0 = frame */
    ldr x10, [x0, #280]         /* frame->world */
    .long 0x9240014A            /* and x10, x10, #1 (NS bit) */
    .long 0xD53E1109            /* mrs x9, scr_el3 */
    .long 0x927FF929            /* and x9, x9, #~1 (clear NS) */
    .long 0xB2760529            /* orr x9, x9, #0xC00 (RW | ST: the
                                 * secure timer belongs to the
                                 * secure world) */
    .long 0xAA0A0129            /* orr x9, x9, x10 (NS = world) */
    .long 0xD51E1109            /* msr scr_el3, x9 */
    .long 0xD5033FDF            /* isb */
    ldr x9, [x0, #248]          /* frame->sp */
    .long 0xD51C4109            /* msr sp_el1, x9 */
    ldr x9, [x0, #256]          /* frame->elr */
    .long 0xD51E4029            /* msr elr_el3, x9 */
    ldr x9, [x0, #264]          /* frame->spsr */
    .long 0xD51E4009            /* msr spsr_el3, x9 */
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
    .long 0xD69F03E0            /* eret */
