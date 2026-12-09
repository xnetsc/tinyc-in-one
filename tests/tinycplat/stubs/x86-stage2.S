/* Stage 2 of the x86_64 BIOS boot stub for the tinycplat tests.
 *
 * Entered at 0000:7E00 in real mode (DL = boot drive, preserved
 * by stage 1).  Walks the CPU through the mode transitions the
 * flat loading contract assumes are already done when a flat
 * image is entered - real mode -> protected mode -> long mode -
 * then enters the flat payload at its link base (0x100000) the
 * way a function is called: a stack is in place, the entry may
 * return.  The payload's result is written to the qemu
 * isa-debug-exit device (port 0x501), so qemu exits with
 * (result << 1) | 1.
 *
 * The payload is loaded from the disk image behind stage 2,
 * first to a real-mode buffer at 0x10000, then copied to its
 * link base in protected mode.  Three fields at the head of
 * this file are patched by the image builder (run_tests.sh):
 *
 *   offset 4: .word payload_sectors  - sectors to load
 *   offset 6: .word payload_lba      - first payload sector (LBA)
 *   offset 8: .long payload_size     - payload size in bytes
 *
 * Page tables identity-map the first 8 MiB (2 MiB pages): the
 * payload at 0x100000 and the stack below 0x200000 live there.
 * The local APIC (0xFEE00000) and IOAPIC (0xFEC00000) pages are
 * identity-mapped too, through a second PD under PDPT[3]: the
 * platform library drives both through MMIO.
 *
 * Linked as a raw binary at 0x7E00.
 */
    .code16
    .text
    .globl _start
_start:
    jmp real_start
    .word 0x4C50            /* 'PL' sanity marker */
payload_sectors:
    .word 0
payload_lba:
    .word 0
payload_size:
    .long 0
boot_drive:
    .byte 0

real_start:
    xor %ax, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %dl, boot_drive

    /* ---- load the payload to 0x10000 with EDD (LBA) reads ---- */
    mov payload_sectors, %cx    /* sectors remaining */
    mov payload_lba, %ax
    mov %ax, dap_lba            /* current LBA (low word) */
    mov $0x1000, %ax
    mov %ax, dap_seg            /* current buffer segment */
load_loop:
    test %cx, %cx
    jz load_done
    mov %cx, %ax
    cmp $64, %ax
    jbe 1f
    mov $64, %ax                /* at most 64 sectors (32 KiB) */
1:  mov %ax, dap_count
    mov %ax, %bx                /* chunk, saved */
    mov $dap, %si
    mov $0x42, %ah
    mov boot_drive, %dl
    int $0x13
    jc fail16
    mov dap_seg, %ax
    mov %bx, %dx
    shl $5, %dx                 /* sectors -> paragraphs (x32) */
    add %dx, %ax
    mov %ax, dap_seg
    mov dap_lba, %ax
    add %bx, %ax
    mov %ax, dap_lba
    sub %bx, %cx
    jmp load_loop
load_done:

    /* ---- A20 on (fast gate) ---- */
    in $0x92, %al
    or $0x02, %al
    and $0xFE, %al
    out %al, $0x92

    /* ---- protected mode ---- */
    cli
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

    /* ---- copy the payload to its link base ---- */
    mov $0x10000, %esi
    mov $0x100000, %edi
    mov payload_size, %ecx
    add $3, %ecx
    shr $2, %ecx
    rep movsl

    /* ---- page tables at 0x70000 (PML4), 0x71000 (PDPT),
           0x72000 (PD), 0x73000 (PD for the APIC window):
           identity map 0..8 MiB in 2 MiB pages, plus the
           IOAPIC and local APIC pages -- */
    mov $0x70000, %edi
    xor %eax, %eax
    mov $0x4000 / 4, %ecx
    rep stosl
    movl $0x71003, 0x70000      /* PML4[0] -> PDPT */
    movl $0x72003, 0x71000      /* PDPT[0] -> PD */
    movl $0x73003, 0x71018      /* PDPT[3] -> PD (APIC window) */
    mov $0x72000, %edi
    mov $0x83, %eax             /* present, writable, 2 MiB page */
    mov $4, %ecx
1:  mov %eax, (%edi)
    add $0x200000, %eax
    add $8, %edi
    loop 1b
    movl $0xFEC00083, 0x73000 + 502 * 8   /* IOAPIC page */
    movl $0xFEE00083, 0x73000 + 503 * 8   /* local APIC page */

    mov $0x70000, %eax
    mov %eax, %cr3
    mov %cr4, %eax
    or $0x620, %eax             /* CR4.PAE | OSFXSR | OSXMMEXCPT:
                                   SSE is part of the mode the
                                   compiled C code assumes (the
                                   x86-64 ABI's variadic prologues
                                   store xmm0-7) */
    mov %eax, %cr4
    mov $0xC0000080, %ecx       /* EFER */
    rdmsr
    or $0x100, %eax             /* LME */
    wrmsr
    mov %cr0, %eax
    or $0x80000002, %eax        /* PG | MP (EM stays clear) */
    mov %eax, %cr0
    ljmp $0x18, $long_start

    .code64
long_start:
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov %ax, %fs
    mov %ax, %gs
    mov $0x1F0000, %rsp
    mov $0x100000, %rax
    call *%rax
    /* eax = the payload's result: exit through isa-debug-exit */
    mov %eax, %ecx
    mov $0x501, %edx
    mov %ecx, %eax
    out %eax, %dx
    cli
1:  hlt
    jmp 1b

    .code16
fail16:
    mov $0xEE, %eax
    mov $0x501, %dx
    out %eax, %dx
1:  hlt
    jmp 1b

    /* ---- disk address packet (EDD) ---- */
    .align 4
dap:
    .byte 0x10                  /* packet size */
    .byte 0
dap_count:
    .word 0
    .word 0                     /* buffer offset */
dap_seg:
    .word 0x1000                /* buffer segment */
dap_lba:
    .quad 0

    /* ---- GDT ---- */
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
