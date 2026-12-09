/* bootagent.ld - the boot agent's link layout.
 *
 * One load segment at the agent's address and nothing
 * below it: QEMU hands an ELF kernel image to OpenSBI at
 * the image's lowest load address (hw/riscv/boot.c: the
 * fw_dynamic next address is the low address, not the ELF
 * entry), so the first byte loaded must be the agent's
 * first instruction.
 */
SECTIONS {
  . = 0xE1000000;
  .text : { *(.text*) }
  .rodata : { *(.rodata*) }
  .data : { *(.data*) }
  __bss_start = .;
  .bss : { *(.bss*) *(COMMON) }
  _end = .;
  /DISCARD/ : { *(.note*) *(.eh_frame*) *(.comment)
                *(.riscv.attributes) }
}
