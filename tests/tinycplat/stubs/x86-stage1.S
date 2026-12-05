/* Stage 1 of the x86_64 BIOS boot stub for the tinycplat tests:
 * the boot sector.  The BIOS loads it at 0000:7C00 and enters it
 * in real mode with DL = the boot drive.  It loads stage 2
 * (STAGE2_SECTORS sectors immediately behind this one) to
 * 0000:7E00 and jumps there, preserving DL.
 *
 * Assembled and linked as a raw 512-byte binary at 0x7C00.
 */
    .code16
    .text
    .globl _start
_start:
    cli
    xor %ax, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov $0x7C00, %sp
    sti
    mov $0x7E00, %bx        /* ES:BX = 0000:7E00 */
    mov $0x02, %ah          /* BIOS read sectors */
    mov $STAGE2_SECTORS, %al
    mov $0x00, %ch          /* cylinder 0 */
    mov $0x02, %cl          /* sector 2 */
    mov $0x00, %dh          /* head 0 */
    int $0x13
    jc fail
    ljmp $0x0000, $0x7E00
fail:
    /* exit code 0xEE through the qemu debug-exit device */
    mov $0xEE, %eax
    mov $0x501, %dx
    out %eax, %dx
1:  hlt
    jmp 1b

    .org 510
    .word 0xAA55
