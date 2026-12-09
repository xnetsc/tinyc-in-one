/* realmpay-entry.s - entry shim for the realm guest image
 * (realmpay.c).  The image is linked -nostdlib, so this shim
 * replaces the flat start shim: the RMM enters a fresh REC
 * with no usable stack, so the shim's first act is to plant
 * one (top of the image's last granule), then it calls the
 * C entry.  __tinyc_flat_entry must be the first byte of the
 * image - the REC's start address is the image base.
 *
 * Encodings are emitted as words where TCC's assembler has
 * no mnemonic (the convention of the library's own .s files).
 */
    .text
    .globl __tinyc_flat_entry
__tinyc_flat_entry:
    .long 0xD288000A        /* movz x10, #0x4000 */
    .long 0x9100015F        /* add sp, x10, #0 (mov sp, x10) */
    bl main
1:  wfi
    b 1b

/* rp_call(io): an SMC with io[0..7] as x0..x7, results back
 * in the same array.  RSI calls, the RSI host call and the
 * realm's PSCI calls all travel this one instruction. */
    .globl rp_call
rp_call:
    mov x9, x0
    ldp x0, x1, [x9, #0]
    ldp x2, x3, [x9, #16]
    ldp x4, x5, [x9, #32]
    ldp x6, x7, [x9, #48]
    .long 0xD4000003        /* smc #0 */
    stp x0, x1, [x9, #0]
    stp x2, x3, [x9, #16]
    stp x4, x5, [x9, #32]
    stp x6, x7, [x9, #48]
    ret
