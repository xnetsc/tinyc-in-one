/* Partition stage 1 of the x86_64 BIOS boot stub set the
 * deployment tool installs: the code area of a FAT
 * partition's boot sector (the BPB area, bytes 0..89, is the
 * filesystem's and is preserved by the tool; this file's
 * first 90 bytes are zero for exactly that reason).
 *
 * Entered at 0000:7C00 by the disk's chain loader with
 * DL = boot drive and DS:SI pointing at this partition's
 * table entry - the standard partition-boot handoff.  Loads
 * stage 2 (16 sectors, tests/tinycplat/stubs/x86-stage2.S)
 * from partition sector 8 to 0000:7E00 with an EDD (LBA)
 * read, fills in stage 2's payload LBA word (its offset 6)
 * with partition start + 24, and jumps to stage 2 with DL
 * still holding the drive.
 *
 * Linked as a raw binary at 0x7C00, exactly 512 bytes.
 */
    .code16
    .text
    .globl _start
_start:
    .fill 90, 1, 0            /* the BPB area: not ours */

real_start:
    cli
    xor %ax, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov $0x7C00, %sp
    sti
    mov %dl, drive
    mov 8(%si), %eax          /* partition start LBA */
    mov %eax, part_lba
    add $8, %eax              /* stage 2 at partition +8 */
    mov %eax, dap_lba
    mov $dap, %si
    mov $0x42, %ah
    mov drive, %dl
    int $0x13
    jc fail
    mov part_lba, %eax
    add $24, %eax             /* the payload at partition +24 */
    mov %ax, 0x7E06           /* stage 2's payload_lba word */
    mov drive, %dl
    ljmp $0x0000, $0x7E00

fail:
    mov $0xEE, %eax
    mov $0x501, %dx
    out %eax, %dx
1:  hlt
    jmp 1b

drive:
    .byte 0
part_lba:
    .long 0

    .align 4
dap:
    .byte 0x10                  /* packet size */
    .byte 0
    .word 16                    /* stage 2 sectors */
    .word 0                     /* buffer offset */
    .word 0x07E0                /* buffer segment (0x7E00) */
dap_lba:
    .quad 0

    .fill 510 - (. - _start), 1, 0
    .word 0xAA55
