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
