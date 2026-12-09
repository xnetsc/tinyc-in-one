/* Machine-mode stub for the riscv64 Linux-guest acceptance payload
 * (vmmrv.c): the virt-stub contract plus the two M-mode unlocks the
 * hypervisor payload needs -- mcounteren wide open (the guest kernel
 * reads time via rdtime and the cycle/instret counters via perf) and
 * menvcfg.STCE set (Sstc: lets the payload arm vstimecmp for the
 * guest's SBI TIME implementation). Payload loads at 0x80200000 and
 * enters in HS mode; the payload's exit code reaches the QEMU test
 * finisher exactly like the other riscv stubs. The M trap vector only
 * serves the finisher path: machine interrupts are not used.
 * The stub stack sits at the top of the hypervisor window
 * (0x81000000): the payload's memory image extends past 0x80400000,
 * where the shared riscv stub parks its stack, and the flat start
 * shim's BSS sweep would eat a stack placed inside the image. */
    .text
    .globl _start
_start:
    li sp, 0x81000000               /* stub stack: window top */
    li t0, 0xF0FFFF
    csrw medeleg, t0                /* incl. page faults + ecall-from-VS */
    li t0, 0x222
    csrw mideleg, t0                /* SSIP/STIP/SEIP delegate to S/HS */
    li t0, -1
    csrw mcounteren, t0             /* counters readable below M */
    li t0, (1 << 63)
    csrw 0x30A, t0                  /* menvcfg.STCE = 1 (Sstc unlock) */
    li t0, -1
    csrw pmpaddr0, t0               /* PMP: all memory, R/W/X */
    li t0, 0x1F
    csrw pmpcfg0, t0
    la t0, m_trap
    csrw mtvec, t0
    li t0, (1 << 11)                /* mstatus.MPP = S */
    csrw mstatus, t0
    li t0, 0x80200000
    csrw mepc, t0
    la ra, exit
    mret

exit:
    slli a0, a0, 16                 /* sifive_test finisher: code in */
    li t1, 0x3333                   /* bits 31:16 over 0x3333 = exit */
    or a0, a0, t1
    li t0, 0x100000
    sw a0, 0(t0)
1:  j 1b

m_trap:
    j m_trap                        /* unused: no machine IRQ sources */
