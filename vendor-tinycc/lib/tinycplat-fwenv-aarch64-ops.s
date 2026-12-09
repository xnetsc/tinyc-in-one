/* tinycplat-fwenv-aarch64-ops.s - the entry primitive of
 * the CCA firmware-environment construction face.
 *
 * tinycplat_fwenv_enter_asm(entry, params) performs the
 * handoff BL2 performs into BL31: the TF-A entry point
 * goes to ELR_EL3, the SPSR is the platform BL31
 * descriptor's SPSR (EL3h, every exception masked), the
 * parameter block pointer goes to x0, x1..x7 are zeroed,
 * EL3 translations are invalidated (the constructor runs
 * with the MMU off; this matches BL2's own sequence),
 * and an exception return takes the machine into TF-A.
 * It does not return.
 *
 * Encodings are emitted as .long where TCC's assembler
 * has no mnemonic (the library's standing convention);
 * every word was checked against the GNU assembler's
 * encoding of the annotated instruction.
 */

    .text

    .globl tinycplat_fwenv_enter_asm
tinycplat_fwenv_enter_asm:
    mov x9, x0                  /* x9 = TF-A entry point */
    mov x0, x1                  /* x0 = parameter block */
    .long 0xAA1F03E1            /* mov x1, xzr */
    .long 0xAA1F03E2            /* mov x2, xzr */
    .long 0xAA1F03E3            /* mov x3, xzr */
    .long 0xAA1F03E4            /* mov x4, xzr */
    .long 0xAA1F03E5            /* mov x5, xzr */
    .long 0xAA1F03E6            /* mov x6, xzr */
    .long 0xAA1F03E7            /* mov x7, xzr */
    .long 0xD51E4029            /* msr elr_el3, x9 */
    .long 0xD28079A9            /* movz x9, #0x3cd (SPSR: EL3h,
                                   all exceptions masked) */
    .long 0xD51E4009            /* msr spsr_el3, x9 */
    .long 0xD50E871F            /* tlbi alle3 */
    .long 0xD5033F9F            /* dsb sy */
    .long 0xD5033FDF            /* isb */
    .long 0xD69F03E0            /* eret */
1:  wfi
    b 1b
