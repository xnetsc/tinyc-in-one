/* Stage 2 of the x86_64 BIOS boot stub for the round-192
 * ccflow TDX rig - the big-payload variant of
 * tests/tinycplat/stubs/x86-stage2.S.
 *
 * The shared stage 2 stages the whole payload through a
 * real-mode buffer at 0x10000 and copies it to its link
 * base in one protected-mode pass, which caps the payload
 * at the distance between the buffer and the link base
 * (and puts the stack inside a large payload's span).  The
 * ccflow TDX payload is several MiB - it carries the TDX
 * face's page pool in its BSS - so this variant moves the
 * payload in 32 KiB chunks: each chunk is read with EDD
 * into the same real-mode buffer and immediately moved to
 * its place at the link base with the BIOS extended-memory
 * move (int 15h, AH=87h), all from real mode.  The mode
 * transitions and the entry contract are the shared stub's:
 * the payload is entered at its link base (0x100000) the
 * way a function is called, and its result is written to
 * the qemu isa-debug-exit device (port 0x501), so qemu
 * exits with (result << 1) | 1.
 *
 * Differences from the shared stub, all geometry:
 *   - chunked loading, any payload size;
 *   - page tables identity-map the first 32 MiB (2 MiB
 *     pages), so the payload, its BSS, the service
 *     channel window at 0x600000 and a data buffer at
 *     16 MiB are all mapped;
 *   - the stack is at 0x1E00000 (30 MiB), clear of every
 *     other occupant.
 *
 * The local APIC (0xFEE00000) and IOAPIC (0xFEC00000)
 * pages are identity-mapped too, through a second PD
 * under PDPT[3]: the platform library drives both through
 * MMIO.
 *
 * Three fields at the head of this file are patched by
 * the image builder (run_ccflow_tdx.sh), at the same
 * offsets as the shared stub's:
 *
 *   offset 4: .word payload_sectors  - sectors to load
 *   offset 6: .word payload_lba      - first payload sector (LBA)
 *   offset 8: .long payload_size     - payload size in bytes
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
    mov %ax, %ss
    mov %dl, boot_drive

    /* ---- chunked load: EDD to 0x10000, int15/87 up ---- */
    mov payload_sectors, %ax
    mov %ax, sec_left
    mov payload_lba, %ax
    mov %ax, dap_lba
    movl $0x100000, copy_dst
chunk_loop:
    cmpw $0, sec_left
    je load_done
    mov sec_left, %ax
    cmp $64, %ax
    jbe 1f
    mov $64, %ax                /* at most 64 sectors (32 KiB) */
1:  mov %ax, dap_count
    mov %ax, chunk_secs
    mov $dap, %si
    mov $0x42, %ah
    mov boot_drive, %dl
    int $0x13
    jc fail16
    /* move the chunk: source linear 0x10000, destination
     * copy_dst, word count = sectors * 256 */
    mov chunk_secs, %ax
    shl $8, %ax                 /* sectors -> words (x256) */
    mov %ax, %cx
    /* the source descriptor's base is the fixed 0x10000,
     * already in the table; set the destination's base */
    /* destination descriptor base: copy_dst */
    mov copy_dst, %eax
    mov %ax, gdt_dst + 2
    shr $16, %eax
    mov %al, gdt_dst + 4
    mov %ah, gdt_dst + 7
    push %ds
    pop %es                     /* ES:SI -> the table */
    mov $gdt87, %si
    mov $0x87, %ah
    int $0x15
    jc fail16
    /* advance */
    mov chunk_secs, %ax
    add %ax, dap_lba
    sub %ax, sec_left
    movzwl %ax, %eax
    shl $9, %eax                /* sectors -> bytes */
    add %eax, copy_dst
    jmp chunk_loop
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

    /* ---- page tables at 0x70000 (PML4), 0x71000 (PDPT),
           0x72000 (PD), 0x73000 (PD for the APIC window):
           identity map 0..32 MiB in 2 MiB pages, plus the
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
    mov $16, %ecx
1:  mov %eax, (%edi)
    add $0x200000, %eax
    add $8, %edi
    loop 1b
    movl $0xFEC00083, 0x73000 + 502 * 8   /* IOAPIC page */
    movl $0xFEE00083, 0x73000 + 503 * 8   /* local APIC page */

    mov $0x70000, %eax
    mov %eax, %cr3
    mov %cr4, %eax
    or $0x20, %eax              /* CR4.PAE */
    mov %eax, %cr4
    mov $0xC0000080, %ecx       /* EFER */
    rdmsr
    or $0x100, %eax             /* LME */
    wrmsr
    mov %cr0, %eax
    or $0x80000000, %eax        /* PG */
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
    mov $0x1E00000, %rsp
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

    /* ---- working variables ---- */
sec_left:
    .word 0
chunk_secs:
    .word 0
copy_dst:
    .long 0

    /* ---- disk address packet (EDD) ---- */
    .align 4
dap:
    .byte 0x10                  /* packet size */
    .byte 0
dap_count:
    .word 0
    .word 0                     /* buffer offset */
    .word 0x1000                /* buffer segment: 0x10000 */
dap_lba:
    .quad 0

    /* ---- int 15h AH=87h descriptor table ---- */
    .align 8
gdt87:
    .quad 0, 0                  /* dummy */
gdt_src:
    .word 0xFFFF                /* limit 15:0 (bytes - 1) */
    .word 0x0000                /* base 15:0 */
    .byte 0x01                  /* base 23:16 -> 0x10000 */
    .byte 0x93                  /* access: data, writable */
    .byte 0x00                  /* limit 19:16 + flags */
    .byte 0x00                  /* base 31:24 */
gdt_dst:
    .word 0xFFFF
    .word 0x0000
    .byte 0x10                  /* base 23:16 -> 0x100000 */
    .byte 0x93
    .byte 0x00
    .byte 0x00
    .quad 0, 0                  /* BIOS CS */
    .quad 0, 0                  /* BIOS SS */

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
