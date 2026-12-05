/* tinycplat x86_64 layer-1 machine operations.
 *
 * Assembled by TCC's own assembler (AT&T syntax) as part of
 * libtinycplat.a.  These are the primitive operations the C
 * header declares; everything above them is plain C.
 */

    .text

/* --- interrupt flag / cpu state --- */

    .globl tinycplat_irq_enable
tinycplat_irq_enable:
    sti
    ret

    .globl tinycplat_irq_disable
tinycplat_irq_disable:
    cli
    ret

    .globl tinycplat_irq_is_enabled
tinycplat_irq_is_enabled:
    pushfq
    pop %rax
    shr $9, %rax
    and $1, %rax
    ret

    .globl tinycplat_cpu_halt
tinycplat_cpu_halt:
    hlt
    ret

    .globl tinycplat_cpu_relax
tinycplat_cpu_relax:
    pause
    ret

    .globl tinycplat_breakpoint
tinycplat_breakpoint:
    int3
    ret

/* --- port IO --- */

    .globl tinycplat_outb
tinycplat_outb:
    mov %edi, %edx
    mov %esi, %eax
    out %al, %dx
    ret

    .globl tinycplat_outw
tinycplat_outw:
    mov %edi, %edx
    mov %esi, %eax
    out %ax, %dx
    ret

    .globl tinycplat_outl
tinycplat_outl:
    mov %edi, %edx
    mov %esi, %eax
    out %eax, %dx
    ret

    .globl tinycplat_inb
tinycplat_inb:
    mov %edi, %edx
    in %dx, %al
    movzbq %al, %rax
    ret

    .globl tinycplat_inw
tinycplat_inw:
    mov %edi, %edx
    in %dx, %ax
    movzwq %ax, %rax
    ret

    .globl tinycplat_inl
tinycplat_inl:
    mov %edi, %edx
    in %dx, %eax
    ret

/* --- MSR --- */

    .globl tinycplat_rdmsr
tinycplat_rdmsr:
    mov %edi, %ecx
    rdmsr
    shl $32, %rdx
    or %rdx, %rax
    ret

    .globl tinycplat_wrmsr
tinycplat_wrmsr:
    mov %edi, %ecx
    mov %rsi, %rax
    mov %rsi, %rdx
    shr $32, %rdx
    wrmsr
    ret

/* --- control registers --- */

    .globl tinycplat_read_cr0
tinycplat_read_cr0:
    mov %cr0, %rax
    ret
    .globl tinycplat_write_cr0
tinycplat_write_cr0:
    mov %rdi, %cr0
    ret
    .globl tinycplat_read_cr2
tinycplat_read_cr2:
    mov %cr2, %rax
    ret
    .globl tinycplat_read_cr3
tinycplat_read_cr3:
    mov %cr3, %rax
    ret
    .globl tinycplat_write_cr3
tinycplat_write_cr3:
    mov %rdi, %cr3
    ret
    .globl tinycplat_read_cr4
tinycplat_read_cr4:
    mov %cr4, %rax
    ret
    .globl tinycplat_write_cr4
tinycplat_write_cr4:
    mov %rdi, %cr4
    ret
    .globl tinycplat_read_cr8
tinycplat_read_cr8:
    mov %cr8, %rax
    ret
    .globl tinycplat_write_cr8
tinycplat_write_cr8:
    mov %rdi, %cr8
    ret

/* --- misc --- */

    .globl tinycplat_cpuid
tinycplat_cpuid:
    push %rbx
    mov %rdx, %r10        /* &a */
    mov %rcx, %r11        /* &b */
    mov %edi, %eax
    mov %esi, %ecx
    cpuid
    mov %eax, (%r10)
    mov %ebx, (%r11)
    mov %ecx, (%r8)
    mov %edx, (%r9)
    pop %rbx
    ret

    .globl tinycplat_rdtsc
tinycplat_rdtsc:
    rdtsc
    shl $32, %rdx
    or %rdx, %rax
    ret

    .globl tinycplat_tlb_flush_page
tinycplat_tlb_flush_page:
    invlpg (%rdi)
    ret

    .globl tinycplat_tlb_flush_all
tinycplat_tlb_flush_all:
    mov %cr3, %rax
    mov %rax, %cr3
    ret

    .globl tinycplat_cache_flush
tinycplat_cache_flush:
    wbinvd
    ret

    .globl tinycplat_io_wait
tinycplat_io_wait:
    mov $0x80, %edx
    out %al, %dx
    ret

    .globl tinycplat_lgdt
tinycplat_lgdt:
    lgdt (%rdi)
    ret

    .globl tinycplat_lidt
tinycplat_lidt:
    lidt (%rdi)
    ret

    .globl tinycplat_sgdt
tinycplat_sgdt:
    sgdt (%rdi)
    ret

    .globl tinycplat_sidt
tinycplat_sidt:
    sidt (%rdi)
    ret

/* internal: current code segment selector, for IDT gate fill */
    .globl __tinycplat_read_cs
__tinycplat_read_cs:
    mov %cs, %eax
    ret
