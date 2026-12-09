/* fwenvctor-entry - the reset shim, EL3 vectors and CPU pen
 * of the round-178 construction rig.
 *
 * The image is linked at the constructor home (0x42000000)
 * and loaded at flash address 0 as QEMU's -bios image, so
 * execution starts on the flash copy.  Every CPU arrives
 * here at EL3:
 *
 *   - CPU0 (affinity 0) copies the image to its linked home
 *     and jumps to ctor_start there; the C side then owns
 *     the machine.
 *   - The secondary waits in the pen (a shared DRAM word)
 *     until the C side releases it with an entry point -
 *     the service Linux, dropped straight to EL2 with the
 *     state Linux's booting rules ask for.
 *
 * After the copy only the pen and the vector table are
 * still used from this file; the vectors give the
 * constructor its PSCI subset (the service kernel powers
 * itself off through it when the firmware bytes are
 * delivered, and parks its CPU).
 *
 * System-register and wide-immediate instructions are
 * emitted as .long encodings (TCC's assembler names only
 * FPCR/FPSR), each annotated with its mnemonic; every word
 * was checked against the GNU assembler's encoding of the
 * annotated instruction.
 */

    .text

/* --- reset shim (offset 0) --- */

    .globl __tinyc_flat_entry
__tinyc_flat_entry:
    .long 0xD53800A9            /* mrs x9, mpidr_el1 */
    .long 0x92401D29            /* and x9, x9, #0xff */
    .long 0xF100013F            /* cmp x9, #0 */
    bne fwenv_pen
    /* CPU0: copy 1 MiB from flash (address 0) home.  Two
     * walking pointers: TCC's assembler drops the register
     * offset of str [rn, rm], so no such form appears. */
    .long 0xAA1F03EA            /* mov x10, xzr (src cursor) */
    .long 0xD2A8400C            /* movz x12, #0x4200, lsl #16 */
    .long 0xD2A0020D            /* movz x13, #0x10, lsl #16 */
    .long 0x8B0D014D            /* add x13, x10, x13 (src end) */
1:  ldr x11, [x10]
    str x11, [x12]
    .long 0x9100214A            /* add x10, x10, #8 */
    .long 0x9100218C            /* add x12, x12, #8 */
    .long 0xEB0D015F            /* cmp x10, x13 */
    blo 1b
    .long 0xD2A8400C            /* movz x12, #0x4200, lsl #16 */
    .long 0x9104018C            /* add x12, x12, #0x100 */
    .long 0xD61F0180            /* br x12 */

/* --- the secondary pen (still on the flash copy) --- */

fwenv_pen:
    .long 0xD2A8342A            /* movz x10, #0x41a1, lsl #16
                                   (pen base 0x41A10000) */
    .long 0x91000529            /* add x9, x9, #1 (release id) */
1:  .long 0xD503205F            /* wfe */
    ldr x11, [x10, #0]
    .long 0xEB09017F            /* cmp x11, x9 */
    bne 1b
    ldr x0, [x10, #16]          /* arg0 (the DTB address) */
    ldr x11, [x10, #8]          /* entry point */
    /* this CPU's EL3 stack: 0x41A18000 */
    .long 0xD2A8342C            /* movz x12, #0x41a1, lsl #16 */
    .long 0x9140218C            /* add x12, x12, #0x8000 */
    .long 0x9100019F            /* mov sp, x12 */
    b fwenv_pen_tail

/* The pen tail finishes the EL2 drop (its own vector base
 * first, so this kernel's PSCI calls land in the
 * constructor's EL3 from the first call on).  x11 = entry,
 * x0 = arg0 are preserved across the branch. */
    .globl fwenv_pen_tail
fwenv_pen_tail:
    .long 0xD2A8400C            /* movz x12, #0x4200, lsl #16 */
    .long 0x9120018C            /* add x12, x12, #0x800 */
    .long 0xD51EC00C            /* msr vbar_el3, x12 */
    .long 0xD280A62C            /* movz x12, #0x531 */
    .long 0xF2A7C0EC            /* movk x12, #0x3e07, lsl #16 */
    .long 0xF2C7DF0C            /* movk x12, #0x3ef8, lsl #32
                                   (SCR_EL3 = 0x3FE83E070531:
                                   NS, RES1, HCE, RW, APK,
                                   API, EEL2, EnSCXT, ATA,
                                   FGTEn, ECVEn, TWEDEn,
                                   AMVOFFEN, EnAS0, ADEn,
                                   HXEn, GCSEn, ENTP2,
                                   RCWMASKEn, TCR2En,
                                   SCTLR2En, PIEn - the
                                   feature gates an EL2
                                   kernel needs open, on
                                   the model of TF-A's own
                                   non-secure context, so
                                   its feature writes are
                                   not trapped here.  TRNDR
                                   stays clear: that bit
                                   TRAPS RNDR reads, it does
                                   not enable them) */
    .long 0xD51E110C            /* msr scr_el3, x12 */
    .long 0xD28001EC            /* movz x12, #0xf */
    .long 0xD51ECCAC            /* msr icc_sre_el3, x12
                                   (SRE | DFB | DIB | Enable:
                                   bit 3 is what lets the EL2
                                   kernel set its own SRE_EL2;
                                   0x7 here silently leaves the
                                   kernel's CPU interface in the
                                   memory-mapped model and no
                                   interrupt is ever signalled) */
    .long 0xD282200C            /* movz x12, #0x1100 */
    .long 0xD51E114C            /* msr cptr_el3, x12 (EZ | ESM:
                                   EL2 SVE/SME not trapped,
                                   FP/SIMD untrapped) */
    .long 0xD280006C            /* movz x12, #0x3 */
    .long 0xD51CE10C            /* msr cnthctl_el2, x12
                                   (EL1PCTEN | EL1VCTEN) */
    .long 0xAA1F03EC            /* mov x12, xzr */
    .long 0xD51CE06C            /* msr cntvoff_el2, x12 */
    .long 0xD2B0000C            /* movz x12, #0x8000, lsl #16
                                   (HCR_EL2.RW) */
    .long 0xD51C110C            /* msr hcr_el2, x12 */
    .long 0xD281060C            /* movz x12, #0x830 */
    .long 0xF2A618AC            /* movk x12, #0x30c5, lsl #16
                                   (SCTLR_EL2 = 0x30C50830:
                                   RES1 pattern, MMU off) */
    .long 0xD51C100C            /* msr sctlr_el2, x12 */
    .long 0xD53800AC            /* mrs x12, mpidr_el1 */
    .long 0xD51C00AC            /* msr vmpidr_el2, x12 */
    .long 0xD280792C            /* movz x12, #0x3c9 */
    .long 0xD51E400C            /* msr spsr_el3, x12 (EL2h,
                                   exceptions masked) */
    .long 0xD51E402B            /* msr elr_el3, x11 */
    .long 0xAA1F03E1            /* mov x1, xzr */
    .long 0xAA1F03E2            /* mov x2, xzr */
    .long 0xAA1F03E3            /* mov x3, xzr */
    .long 0xD5033FDF            /* isb */
    .long 0xD69F03E0            /* eret */
1:  .long 0xD503205F            /* wfe (unreachable) */
    b 1b

/* --- DRAM-side primary entry (offset 0x100) --- */

    .org 0x100
    .globl ctor_start
ctor_start:
    .long 0xD2A84309            /* movz x9, #0x4218, lsl #16 */
    .long 0x9100013F            /* add sp, x9, #0 (stack top
                                   0x42180000; MOVZ cannot
                                   name SP - Rd 31 is XZR
                                   there - so SP is loaded
                                   through the ADD form) */
    bl main
1:  .long 0xD503205F            /* wfe */
    b 1b

/* diagnostic helper (mode 3 only): store the reset values of
 * the EL3/EL2 control registers this CPU was handed, so the
 * C side can print what QEMU reset left before the pen tail
 * overwrites its subset.  x0 = uint64_t out[7]. */
    .globl ctor_dump_regs
ctor_dump_regs:
    .long 0xD53E1102            /* mrs x2, scr_el3 */
    .long 0xF9000002            /* str x2, [x0] */
    .long 0xD53E1142            /* mrs x2, cptr_el3 */
    .long 0xF9000402            /* str x2, [x0, #8] */
    .long 0xD53ECCA2            /* mrs x2, icc_sre_el3 */
    .long 0xF9000802            /* str x2, [x0, #16] */
    .long 0xD53E1322            /* mrs x2, mdcr_el3 */
    .long 0xF9000C02            /* str x2, [x0, #24] */
    .long 0xD53E1002            /* mrs x2, sctlr_el3 */
    .long 0xF9001002            /* str x2, [x0, #32] */
    .long 0xD53C1102            /* mrs x2, hcr_el2 */
    .long 0xF9001402            /* str x2, [x0, #40] */
    .long 0xD53CE102            /* mrs x2, cnthctl_el2 */
    .long 0xF9001802            /* str x2, [x0, #48] */
    ret

/* helper: primary's VBAR (called from C) */
    .globl ctor_set_vbar
ctor_set_vbar:
    .long 0xD2A84009            /* movz x9, #0x4200, lsl #16 */
    .long 0x91200129            /* add x9, x9, #0x800 */
    .long 0xD51EC009            /* msr vbar_el3, x9 */
    .long 0xD5033FDF            /* isb */
    ret

/* helper: wake the pen (called from C after the release
 * word is stored) */
    .globl ctor_sev
ctor_sev:
    .long 0xD503209F            /* sev */
    ret

/* --- EL3 vector table (offset 0x800) --- */

    .org 0x800
    .align 2048
    .globl ctor_vectors
ctor_vectors:
    b ctor_exc_entry
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    b ctor_exc_entry
        nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop

/* Common exception entry: build the register frame the C
 * handler reads (x0..x17, then ELR, SPSR, ESR), call it,
 * restore (the handler's x0 is the SMC result), return. */
ctor_exc_entry:
    .long 0xD10443FF            /* sub sp, sp, #272 */
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    .long 0xD53E4029            /* mrs x9, elr_el3 */
    str x9, [sp, #144]
    .long 0xD53E4009            /* mrs x9, spsr_el3 */
    str x9, [sp, #152]
    .long 0xD53E5209            /* mrs x9, esr_el3 */
    str x9, [sp, #160]
    mov x0, sp
    bl ctor_exc
    ldr x9, [sp, #144]
    .long 0xD51E4029            /* msr elr_el3, x9 */
    ldr x9, [sp, #152]
    .long 0xD51E4009            /* msr spsr_el3, x9 */
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldr x1, [sp, #8]
    ldr x0, [sp, #0]
    .long 0x910443FF            /* add sp, sp, #272 */
    .long 0xD69F03E0            /* eret */
