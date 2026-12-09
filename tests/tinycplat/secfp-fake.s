/* secfp-fake.s - the vector table of the homemade secure
 * component for the FP/SIMD world-switch proof, plus the two
 * raw-FP helpers its handlers need (the payload compiler has
 * no FP assembler, so the instructions are hand-encoded words,
 * each verified against the GNU assembler).  The component
 * speaks the same monitor contract as OP-TEE and as secmon's
 * fake: an init entry (a C function in secfp.c) reporting
 * ENTRY_DONE with this table, runtime entries at the table's
 * slots - yield at offset 0, fast at offset 4.
 */
    .text

    .align 2048             /* VBAR_EL1 alignment */
    .globl fp_vectors
fp_vectors:
    b fp_spin               /* +0: yield (std) entry */
    b fp_fast_c             /* +4: fast entry */
    b fp_spin               /* cpu_on */
    b fp_spin               /* cpu_off */
    b fp_spin               /* cpu_resume */
    b fp_spin               /* cpu_suspend */
    b fp_spin               /* fiq */
    b fp_spin               /* system_off */
    b fp_spin               /* system_reset */

    .globl fp_spin
fp_spin:
    b fp_spin

/* fp_compute(tab, out): scalar and vector FP work over the
 * constant table, results as raw bit patterns in out[0..2]:
 *   out[0] = 1.0 / 3.0        (fdiv d0, d0, d1)
 *   out[1] = out[0] * 3.0     (fmul d1, d0, d1)
 *   out[2] = low lane of {1.5, 2.5} * {4.0, 0.5}  (fmul v2.2d)
 */
    .globl fp_compute
fp_compute:
    .long 0xFD400000        /* ldr d0, [x0]        ; 1.0 */
    .long 0xFD400401        /* ldr d1, [x0, #8]    ; 3.0 */
    .long 0x1E611800        /* fdiv d0, d0, d1 */
    .long 0x1E610801        /* fmul d1, d0, d1 */
    .long 0x3DC00402        /* ldr q2, [x0, #16]   ; {1.5, 2.5} */
    .long 0x3DC00803        /* ldr q3, [x0, #32]   ; {4.0, 0.5} */
    .long 0x6E63DC42        /* fmul v2.2d, v2.2d, v3.2d */
    .long 0x9E660002        /* fmov x2, d0 */
    .long 0x9E660023        /* fmov x3, d1 */
    .long 0x9E660044        /* fmov x4, d2 */
    .long 0xF9000022        /* str x2, [x1] */
    .long 0xF9000423        /* str x3, [x1, #8] */
    .long 0xF9000824        /* str x4, [x1, #16] */
    .long 0xD65F03C0        /* ret */

/* fp_set_q31(buf): load q31 from the 16 bytes at buf. */
    .globl fp_set_q31
fp_set_q31:
    .long 0x3DC0001F        /* ldr q31, [x0] */
    .long 0xD65F03C0        /* ret */

/* The constant table fp_compute reads, as raw bit patterns:
 * 1.0, 3.0, then the two vector operands {1.5, 2.5} and
 * {4.0, 0.5}. */
    .align 4
    .globl fp_consts
fp_consts:
    .quad 0x3FF0000000000000    /* 1.0 */
    .quad 0x4008000000000000    /* 3.0 */
    .quad 0x3FF8000000000000    /* 1.5 */
    .quad 0x4004000000000000    /* 2.5 */
    .quad 0x4010000000000000    /* 4.0 */
    .quad 0x3FE0000000000000    /* 0.5 */
