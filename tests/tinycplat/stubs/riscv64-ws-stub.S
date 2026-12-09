/* Boot stub for the tinycplat-ev tests (ws) on qemu's riscv64
 * virt machine: the riscv64-stub.S contract for hart 0, plus a
 * parking loop for hart 1.
 *
 * With -bios none every hart enters at 0x80000000 in M-mode.
 * Hart 0 takes the normal path (stack, payload at 0x80200000,
 * result to the test finisher).  Hart 1 parks on its own stack:
 * it arms MSIE in mie (mstatus.MIE stays clear, so the MSIP
 * pends without trapping) and sleeps in WFI, which a pending
 * MSIP wakes.  The payload releases it by filling the mailbox
 * at 0x803FF000 - [0] entry, [1] stack top, [2] go flag,
 * [3] arg - and ringing its MSIP; the parked hart clears its
 * own MSIP and jumps to the entry with the stack set.
 */
    .text
    .globl _start
_start:
    csrr t0, 0xF14          /* mhartid */
    bnez t0, hart1_park
    li sp, 0x80400000
    la ra, exit
    li t0, 0x80200000       /* payload base */
    jr t0

hart1_park:
    li sp, 0x803F0000
    li t0, 0x8              /* MSIE */
    csrw 0x304, t0          /* mie */
park:
    wfi
    li t0, 0x803FF000
    ld t1, 16(t0)           /* go flag */
    beqz t1, park
    ld sp, 8(t0)            /* stack top */
    ld t1, 0(t0)            /* entry */
    ld a0, 24(t0)           /* arg */
    li t0, 0x2000000        /* CLINT MSIP base */
    csrr t2, 0xF14
    slli t2, t2, 2
    add t0, t0, t2
    sw zero, 0(t0)          /* clear own MSIP */
    jr t1

exit:
    slli a0, a0, 16
    li t1, 0x3333
    or a0, a0, t1
    li t0, 0x100000         /* test finisher */
    sw a0, 0(t0)
1:  j 1b
