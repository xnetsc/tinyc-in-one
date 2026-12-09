/* tinycplat aarch64 layer-1 machine operations.
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * TCC's assembler names only FPCR/FPSR for mrs/msr, so system
 * registers are accessed through their instruction encodings,
 * emitted with .long (TCC's assembler gives .word its x86
 * meaning - 2 bytes - so .word cannot carry an instruction
 * encoding here); each word is annotated with the register
 * it names (S<op0>_<op1>_<CRn>_<CRm>_<op2>) and the mnemonic it
 * encodes.  Barriers and cache/TLB maintenance use the same
 * route where the assembler has no mnemonic.  Names follow
 * tinycplat.h; the two DAIF accessors and the single-line cache
 * ops are internal (double-underscore) helpers for the C side.
 */

    .text

/* --- cpu state --- */

    .globl tinycplat_cpu_halt
tinycplat_cpu_halt:
    wfi
    ret

    .globl tinycplat_cpu_relax
tinycplat_cpu_relax:
    nop
    ret

    .globl tinycplat_breakpoint
tinycplat_breakpoint:
    .long 0xD4200000        /* brk #0 */
    ret

/* --- barriers --- */

    .globl tinycplat_dsb
tinycplat_dsb:
    .long 0xD5033F9F        /* dsb sy */
    ret

    .globl tinycplat_dmb
tinycplat_dmb:
    .long 0xD5033FBF        /* dmb sy */
    ret

    .globl tinycplat_isb
tinycplat_isb:
    .long 0xD5033FDF        /* isb */
    ret

/* --- system registers (mrs = 0xD53.., msr = 0xD51.., Rt = x0) --- */

    .globl tinycplat_current_el
tinycplat_current_el:
    .long 0xD5384240        /* mrs x0, CurrentEL (S3_0_C4_C2_2) */
    ret

    .globl tinycplat_mpidr_read
tinycplat_mpidr_read:
    .long 0xD53800A0        /* mrs x0, mpidr_el1 (S3_0_C0_C0_5) */
    ret

    .globl tinycplat_sctlr_el1_read
tinycplat_sctlr_el1_read:
    .long 0xD5381000        /* mrs x0, sctlr_el1 (S3_0_C1_C0_0) */
    ret
    .globl tinycplat_sctlr_el1_write
tinycplat_sctlr_el1_write:
    .long 0xD5181000        /* msr sctlr_el1, x0 */
    ret

    .globl tinycplat_vbar_el1_read
tinycplat_vbar_el1_read:
    .long 0xD538C000        /* mrs x0, vbar_el1 (S3_0_C12_C0_0) */
    ret
    .globl tinycplat_vbar_el1_write
tinycplat_vbar_el1_write:
    .long 0xD518C000        /* msr vbar_el1, x0 */
    ret

    .globl tinycplat_elr_el1_read
tinycplat_elr_el1_read:
    .long 0xD5384020        /* mrs x0, elr_el1 (S3_0_C4_C0_1) */
    ret

    .globl tinycplat_spsr_el1_read
tinycplat_spsr_el1_read:
    .long 0xD5384000        /* mrs x0, spsr_el1 (S3_0_C4_C0_0) */
    ret

    .globl tinycplat_esr_el1_read
tinycplat_esr_el1_read:
    .long 0xD5385200        /* mrs x0, esr_el1 (S3_0_C5_C2_0) */
    ret

    .globl tinycplat_far_el1_read
tinycplat_far_el1_read:
    .long 0xD5386000        /* mrs x0, far_el1 (S3_0_C6_C0_0) */
    ret

    .globl tinycplat_ttbr0_el1_write
tinycplat_ttbr0_el1_write:
    .long 0xD5182000        /* msr ttbr0_el1, x0 (S3_0_C2_C0_0) */
    ret

    .globl tinycplat_tcr_el1_write
tinycplat_tcr_el1_write:
    .long 0xD5182040        /* msr tcr_el1, x0 (S3_0_C2_C0_2) */
    ret

    .globl tinycplat_mair_el1_write
tinycplat_mair_el1_write:
    .long 0xD518A200        /* msr mair_el1, x0 (S3_0_C10_C2_0) */
    ret

/* DAIF: internal, the public face is the irq on/off surface */
    .globl __tinycplat_daif_read
__tinycplat_daif_read:
    .long 0xD53B4220        /* mrs x0, daif (S3_3_C4_C2_1) */
    ret
    .globl __tinycplat_daif_write
__tinycplat_daif_write:
    .long 0xD51B4220        /* msr daif, x0 */
    ret

/* CPACR_EL1: the FP/SIMD trap control (FPEN, bits 21:20) */
    .globl __tinycplat_cpacr_el1_read
__tinycplat_cpacr_el1_read:
    .long 0xD5381040        /* mrs x0, cpacr_el1 (S3_0_C1_C0_2) */
    ret
    .globl __tinycplat_cpacr_el1_write
__tinycplat_cpacr_el1_write:
    .long 0xD5181040        /* msr cpacr_el1, x0 */
    ret

/* --- generic timer --- */

    .globl tinycplat_cntfrq
tinycplat_cntfrq:
    .long 0xD53BE000        /* mrs x0, cntfrq_el0 (S3_3_C14_C0_0) */
    ret

    .globl tinycplat_cntpct
tinycplat_cntpct:
    .long 0xD53BE020        /* mrs x0, cntpct_el0 (S3_3_C14_C0_1) */
    ret

    .globl tinycplat_cntp_tval_read
tinycplat_cntp_tval_read:
    .long 0xD53BE200        /* mrs x0, cntp_tval_el0 (S3_3_C14_C2_0) */
    ret
    .globl tinycplat_cntp_tval_write
tinycplat_cntp_tval_write:
    .long 0xD51BE200        /* msr cntp_tval_el0, x0 */
    ret

    .globl tinycplat_cntp_ctl_read
tinycplat_cntp_ctl_read:
    .long 0xD53BE220        /* mrs x0, cntp_ctl_el0 (S3_3_C14_C2_1) */
    ret
    .globl tinycplat_cntp_ctl_write
tinycplat_cntp_ctl_write:
    .long 0xD51BE220        /* msr cntp_ctl_el0, x0 */
    ret

/* CNTP CVAL: internal, used by the timer re-arm path */
    .globl __tinycplat_cntp_cval_write
__tinycplat_cntp_cval_write:
    .long 0xD51BE240        /* msr cntp_cval_el0, x0 (S3_3_C14_C2_2) */
    ret

/* --- cache / TLB maintenance --- */

    .globl tinycplat_icache_flush_all
tinycplat_icache_flush_all:
    .long 0xD508751F        /* ic iallu (S1_0_C7_C5_0) */
    .long 0xD5033F9F        /* dsb sy */
    .long 0xD5033FDF        /* isb */
    ret

    .globl tinycplat_tlb_flush_all
tinycplat_tlb_flush_all:
    .long 0xD508871F        /* tlbi vmalle1 (S1_0_C8_C7_0) */
    .long 0xD5033F9F        /* dsb sy */
    .long 0xD5033FDF        /* isb */
    ret

/* internal single-line ops, operand in x0 */
    .globl __tinycplat_tlbi_vae1
__tinycplat_tlbi_vae1:
    .long 0xD5088720        /* tlbi vae1, x0 (S1_0_C8_C7_1) */
    ret
    .globl __tinycplat_dc_civac
__tinycplat_dc_civac:
    .long 0xD50B7E20        /* dc civac, x0 (S3_3_C7_C14_1) */
    ret
    .globl __tinycplat_dc_cvac
__tinycplat_dc_cvac:
    .long 0xD50B7A20        /* dc cvac, x0 (S3_3_C7_C10_1) */
    ret
    .globl __tinycplat_dc_ivac
__tinycplat_dc_ivac:
    .long 0xD5087600        /* dc ivac, x0 (S1_0_C7_C6_0) */
    ret
    .globl __tinycplat_ic_ivau
__tinycplat_ic_ivau:
    .long 0xD50B7520        /* ic ivau, x0 (S3_3_C7_C5_1) */
    ret
