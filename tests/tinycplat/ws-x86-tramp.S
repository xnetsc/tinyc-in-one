/* AP trampoline for the x86_64 ws test (harness code).
 *
 * The BIOS stubs bring up only the BSP.  This blob is copied
 * by the payload to 0x6000 and started on the application
 * processor with an INIT/SIPI sequence (vector 0x06).  It
 * walks the AP through the same mode transitions the stage-2
 * stub performs for the BSP - real mode, protected mode, long
 * mode - reading its parameters from fixed mailboxes below
 * the blob:
 *
 *   0x5F00: CR3 (the BSP's page tables, shared)
 *   0x5F08: stack top for the AP's C entry
 *   0x5F10: the C entry address
 *
 * The GDT mirrors the stage-2 stub's descriptors (0x08 32-bit
 * code, 0x10 data, 0x18 64-bit code).  Linked at 0x6000 and
 * used as a raw binary; run_tests.sh turns it into a C array
 * the payload embeds.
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
    lgdt gdt_ptr
    mov %cr0, %eax
    or $1, %eax
    mov %eax, %cr0
    ljmp $0x08, $prot_start

    .code32
prot_start:
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov %ax, %fs
    mov %ax, %gs
    mov 0x5F00, %eax        /* CR3 from the mailbox */
    mov %eax, %cr3
    mov $0xC0000080, %ecx   /* EFER */
    rdmsr
    or $0x100, %eax         /* LME */
    wrmsr
    mov %cr4, %eax
    or $0x20, %eax          /* PAE */
    mov %eax, %cr4
    mov %cr0, %eax
    or $0x80000000, %eax    /* PG */
    mov %eax, %cr0
    lgdt gdt_ptr
    ljmp $0x18, $long_start

    .code64
long_start:
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov %ax, %fs
    mov %ax, %gs
    mov 0x5F08, %rsp        /* stack top from the mailbox */
    mov 0x5F10, %rax        /* C entry from the mailbox */
    call *%rax
1:  hlt                     /* the C entry does not return */
    jmp 1b

    .align 8
gdt:
    .quad 0
    .quad 0x00CF9A000000FFFF    /* 0x08: 32-bit code */
    .quad 0x00CF92000000FFFF    /* 0x10: 32-bit data */
    .quad 0x00AF9A000000FFFF    /* 0x18: 64-bit code */
gdt_end:
gdt_ptr:
    .word gdt_end - gdt - 1
    .long gdt
