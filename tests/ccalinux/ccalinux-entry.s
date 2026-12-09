/* ccalinux-entry.s - entry shim for the round-188 host
 * payload (ccalinux.c), BL33 under TF-A: plant a stack in
 * open DRAM above the image, then call host_boot.  Same
 * shape as round 165's shim.  __tinyc_flat_entry must be
 * the first byte of the image - BL33 enters at the base.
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
