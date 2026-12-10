/* tinycplat riscv64 layer-1 machine operations.
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * TCC's assembler takes CSR numbers, not CSR names (a name in
 * the CSR operand position is read as a symbol), so the CSR
 * instructions below use the architectural numbers, with the
 * CSR named in the comment beside each one.  The instruction
 * it has no mnemonic for (sfence.vma) is emitted as an
 * encoding with .long (.word is 2 bytes in TCC's assembler).
 * Names follow tinycplat.h; mscratch has no public
 * accessor (it is the trap glue's own register), so its writer
 * is an internal helper.  (Expanded by hand: TCC's assembler
 * runs no preprocessor over .s files, so there are no macros
 * here.)
 */

    .text

/* --- cpu state --- */

    .globl tinycplat_cpu_halt
tinycplat_cpu_halt:
    wfi
    ret

    .globl tinycplat_cpu_relax
tinycplat_cpu_relax:
    nop
    ret

    .globl tinycplat_breakpoint
tinycplat_breakpoint:
    ebreak
    ret

/* --- CSR access: one function per named CSR in tinycplat.h --- */


    .globl tinycplat_mstatus_read
tinycplat_mstatus_read:
    csrr a0, 0x300
    ret
    .globl tinycplat_mstatus_write
tinycplat_mstatus_write:
    csrw 0x300, a0
    ret

    .globl tinycplat_mie_read
tinycplat_mie_read:
    csrr a0, 0x304
    ret
    .globl tinycplat_mie_write
tinycplat_mie_write:
    csrw 0x304, a0
    ret

    .globl tinycplat_mip_read
tinycplat_mip_read:
    csrr a0, 0x344
    ret

    .globl tinycplat_mtvec_read
tinycplat_mtvec_read:
    csrr a0, 0x305
    ret
    .globl tinycplat_mtvec_write
tinycplat_mtvec_write:
    csrw 0x305, a0
    ret

    .globl tinycplat_mepc_read
tinycplat_mepc_read:
    csrr a0, 0x341
    ret

    .globl tinycplat_mcause_read
tinycplat_mcause_read:
    csrr a0, 0x342
    ret

    .globl tinycplat_mhartid_read
tinycplat_mhartid_read:
    csrr a0, 0xF14
    ret

    .globl tinycplat_satp_read
tinycplat_satp_read:
    csrr a0, 0x180
    ret
    .globl tinycplat_satp_write
tinycplat_satp_write:
    csrw 0x180, a0
    ret

    .globl __tinycplat_mscratch_write
__tinycplat_mscratch_write:
    csrw 0x340, a0
    ret

/* --- fences --- */

    .globl tinycplat_fence_i
tinycplat_fence_i:
    fence.i
    ret

/* The compiler runtime's __clear_cache (libtcc1) calls the
 * libgcc helper __riscv_flush_icache on this architecture.
 * A flat program has no libgcc under it, so the platform
 * library provides the helper: a local fence.i is the
 * whole of the operation on the flat machine (the range
 * and flag arguments describe the hosted syscall's
 * multi-hart forms, which have no second hart to reach
 * from here).  Returns 0, as the helper does on success. */
    .globl __riscv_flush_icache
__riscv_flush_icache:
    fence.i
    li a0, 0
    ret

    .globl tinycplat_sfence_vma
tinycplat_sfence_vma:
    .long 0x12000073        /* sfence.vma zero, zero */
    ret

    .globl tinycplat_sfence_vma_va
tinycplat_sfence_vma_va:
    .long 0x12050073        /* sfence.vma a0, zero */
    ret
