/* Minimal chain-loading MBR for the deployment fixtures:
 * relocates itself to 0x0600, finds the active partition,
 * loads its boot sector to 0000:7C00 with an EDD (LBA) read
 * and jumps to it with DL = 0x80 and DS:SI pointing at the
 * partition's table entry in the relocated copy - the
 * handoff part-stage1.S consumes.  The partition table
 * itself (bytes 446..509) is written by the fixture builder,
 * not by this code.
 *
 * Linked as a raw binary at 0x7C00, exactly 512 bytes.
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
    mov $0x7C00, %si
    mov $0x0600, %di
    mov $512, %cx
    rep movsb
    /* continue at the relocated copy */
    push $0
    push $(relocated - _start + 0x0600)
    retf

relocated:
    mov $0x0600 + 446, %si
    mov $4, %cx
scan:
    cmpb $0x80, (%si)
    je found
    add $16, %si
    loop scan
1:  hlt
    jmp 1b

found:
    mov %si, %bp              /* the entry, kept over int13 */
    mov 8(%si), %eax
    mov %eax, 0x0508          /* DAP LBA (scratch at 0x0500) */
    movl $0, 0x050C
    movb $0x10, 0x0500
    movb $0, 0x0501
    movw $1, 0x0502
    movw $0, 0x0504
    movw $0x07C0, 0x0506
    mov $0x0500, %si
    mov $0x42, %ah
    mov $0x80, %dl
    int $0x13
    jc 1f
    mov %bp, %si
    mov $0x80, %dl
    ljmp $0x0000, $0x7C00
1:  hlt
    jmp 1b

    .fill 446 - (. - _start), 1, 0
    /* the partition table is the fixture builder's */
    .fill 64, 1, 0
    .word 0xAA55
