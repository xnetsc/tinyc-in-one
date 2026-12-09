/* ccarealm-entry.s - entry shim for the round-165 host
 * payload (ccflowcca.c), which runs as BL33 under TF-A.
 * TF-A's BL33 handoff provides no stack, so the payload is
 * linked -nostdlib with its own start shim in place of the
 * flat one: plant a stack in open DRAM above the image,
 * then call host_boot (which zeroes .bss and calls main,
 * the flat start shim's two jobs).  __tinyc_flat_entry must
 * be the first byte of the image - BL33 enters at the base.
 *
 * Encodings are emitted as words where TCC's assembler has
 * no mnemonic (the convention of the library's own .s files).
 */
    .text
    .globl __tinyc_flat_entry
__tinyc_flat_entry:
    .long 0xD2AC200A        /* movz x10, #0x6100, lsl #16
                               (x10 = 0x61000000) */
    .long 0x9100015F        /* add sp, x10, #0 (mov sp, x10) */
    bl host_boot
1:  wfi
    b 1b
