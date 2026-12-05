/* Boot stub for the tinycvirt riscv64 tests on qemu's virt
 * machine: the HS-entering counterpart of riscv64-stub.S.
 * With -bios none, qemu enters this stub at 0x80000000 in
 * M-mode; the flat payload is loaded at 0x80200000 (-device
 * loader).
 *
 * The payload is an HS-mode hypervisor, so the stub does the
 * M-mode setup the H extension needs and mrets into the
 * payload at HS: exceptions and the standard interrupts are
 * delegated down, PMP opens all of memory, and unexpected
 * M-mode traps hang in the stub where they are visible.  The
 * payload's result (a0) goes to the virt machine's test
 * finisher (0x100000), like the tinycplat stub.
 */
    .text
    .globl _start
_start:
    li sp, 0x80400000
    li t0, 0xF0FFFF
    csrw medeleg, t0        /* delegate exceptions to S/HS,
                             * including the H extension's own
                             * (bits 20-23: guest page faults
                             * and virtual-instruction faults -
                             * without those bits a guest
                             * fault lands back here in M) */
    li t0, 0x222
    csrw mideleg, t0        /* delegate SS/ST/SE interrupts */
    li t0, -1
    csrw pmpaddr0, t0       /* all of memory ... */
    li t0, 0x1F
    csrw pmpcfg0, t0        /* ... R/W/X, NAPOT */
    la t0, m_trap
    csrw mtvec, t0
    li t0, (1 << 11)        /* mstatus.MPP = S */
    csrw mstatus, t0
    li t0, 0x80200000       /* payload base */
    csrw mepc, t0
    la ra, exit             /* the entry "returns" here */
    mret

exit:
    slli a0, a0, 16
    li t1, 0x3333
    or a0, a0, t1
    li t0, 0x100000         /* test finisher */
    sw a0, 0(t0)
1:  j 1b

m_trap:
    j m_trap                /* an M-mode trap here is a bug */
