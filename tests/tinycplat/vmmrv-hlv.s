/* Fence helpers for the riscv64 VMM payload's SBI RFENCE
 * implementation. Encodings verified against GNU as (rv64g_h):
 * fence.i = 0x0000100F, hfence.vvma zero,zero = 0x22000073.
 * (The MMIO instruction fetch does not use HLV: QEMU 8.2's HLV
 * faults into the HS host path on this guest's block-mapped
 * kernel tables, so vmmrv.c walks the guest tables itself.) */
    .text
    .globl rv_fence_i
rv_fence_i:
    .long 0x0000100F      /* fence.i */
    ret

    .globl rv_hfence_vvma_all
rv_hfence_vvma_all:
    .long 0x22000073      /* hfence.vvma zero, zero */
    ret
