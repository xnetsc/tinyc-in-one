/* riscv64-peer-stub.S - the assembly floor of the peer
 * seat's entry stub (riscv64-peer-stub.c is the rest).
 *
 * The stub is the machine's M-mode firmware: every hart
 * enters here at the RAM base, and what compiled C cannot
 * do - set the first stack, take the first trap, drop a
 * hart into S-mode, hand a hart back to the parked state -
 * is spelled here.  Everything above this floor is C.
 *
 * The trap frame the dispatch in C reads (offsets in
 * bytes, struct stub_frame in the C file):
 *   x1 @ 0, x2 @ 8, x3 @ 16, x4 @ 24, x5 @ 32, x6 @ 40,
 *   x7 @ 48, x8 @ 56, x9 @ 64, x10 @ 72, x11 @ 80,
 *   x12 @ 88, x13 @ 96, x14 @ 104, x15 @ 112, x16 @ 120,
 *   x17 @ 128, x18 @ 136, x19 @ 144, x20 @ 152, x21 @ 160,
 *   x22 @ 168, x23 @ 176, x24 @ 184, x25 @ 192, x26 @ 200,
 *   x27 @ 208, x28 @ 216, x29 @ 224, x30 @ 232, x31 @ 240,
 *   cause @ 248, epc @ 256, tval @ 264, status @ 272
 */

    .text

/* ---------------------------------------------------------------- */
/* entry: every hart starts here (a0 = hart id from the           */
/* loader, re-read from the CSR so the entry does not depend      */
/* on the loader's courtesy)                                      */
/* ---------------------------------------------------------------- */

    .section .text.entry
    .globl _start
    .align 2
_start:
    csrr    a0, mhartid
    /* this hart's main stack: stub_stacks + (hart+1)*16K */
    la      t0, stub_stacks
    slli    t1, a0, 14
    add     t0, t0, t1
    li      t1, 16384
    add     sp, t0, t1
    /* this hart's trap stack top into mscratch */
    la      t0, stub_trap_stacks
    slli    t1, a0, 12
    add     t0, t0, t1
    li      t1, 4096
    add     t0, t0, t1
    csrw    mscratch, t0
    la      t0, stub_trap
    csrw    mtvec, t0
    /* mstatus clear, except FS = Initial: the FP registers
     * are part of the compiled-C machine contract from the
     * first instruction a payload runs (its variadic
     * prologues use them), exactly as the platform's own
     * boot stub sets it - with FS Off the payload's first
     * FP instruction is an illegal instruction. */
    li      t0, (1 << 13)
    csrw    mstatus, t0
    csrw    mie, zero
    tail    stub_hart_entry

/* ---------------------------------------------------------------- */
/* the trap entry: normalise into the frame, call the C           */
/* dispatch, restore, mret                                        */
/* ---------------------------------------------------------------- */

    .globl stub_trap
    .align 2
stub_trap:
    csrrw   sp, mscratch, sp
    addi    sp, sp, -288
    sd      ra, 0(sp)
    sd      gp, 16(sp)
    sd      tp, 24(sp)
    sd      t0, 32(sp)
    sd      t1, 40(sp)
    sd      t2, 48(sp)
    csrr    t0, mscratch        /* the interrupted sp */
    sd      t0, 8(sp)
    sd      s0, 56(sp)
    sd      s1, 64(sp)
    sd      a0, 72(sp)
    sd      a1, 80(sp)
    sd      a2, 88(sp)
    sd      a3, 96(sp)
    sd      a4, 104(sp)
    sd      a5, 112(sp)
    sd      a6, 120(sp)
    sd      a7, 128(sp)
    sd      s2, 136(sp)
    sd      s3, 144(sp)
    sd      s4, 152(sp)
    sd      s5, 160(sp)
    sd      s6, 168(sp)
    sd      s7, 176(sp)
    sd      s8, 184(sp)
    sd      s9, 192(sp)
    sd      s10, 200(sp)
    sd      s11, 208(sp)
    sd      t3, 216(sp)
    sd      t4, 224(sp)
    sd      t5, 232(sp)
    sd      t6, 240(sp)
    csrr    t0, mcause
    sd      t0, 248(sp)
    csrr    t0, mepc
    sd      t0, 256(sp)
    csrr    t0, mtval
    sd      t0, 264(sp)
    csrr    t0, mstatus
    sd      t0, 272(sp)
    mv      a0, sp
    csrr    a1, mhartid
    call    stub_trap_dispatch
    ld      t0, 256(sp)         /* the dispatch may have */
    csrw    mepc, t0            /* moved the return epc  */
    ld      ra, 0(sp)
    ld      gp, 16(sp)
    ld      tp, 24(sp)
    ld      t0, 32(sp)
    ld      t1, 40(sp)
    ld      t2, 48(sp)
    ld      s0, 56(sp)
    ld      s1, 64(sp)
    ld      a0, 72(sp)
    ld      a1, 80(sp)
    ld      a2, 88(sp)
    ld      a3, 96(sp)
    ld      a4, 104(sp)
    ld      a5, 112(sp)
    ld      a6, 120(sp)
    ld      a7, 128(sp)
    ld      s2, 136(sp)
    ld      s3, 144(sp)
    ld      s4, 152(sp)
    ld      s5, 160(sp)
    ld      s6, 168(sp)
    ld      s7, 176(sp)
    ld      s8, 184(sp)
    ld      s9, 192(sp)
    ld      s10, 200(sp)
    ld      s11, 208(sp)
    ld      t3, 216(sp)
    ld      t4, 224(sp)
    ld      t5, 232(sp)
    ld      t6, 240(sp)
    addi    sp, sp, 288
    csrrw   sp, mscratch, sp
    mret

/* ---------------------------------------------------------------- */
/* releases out of the park loop                                  */
/* ---------------------------------------------------------------- */

/* void stub_enter_s(uint64 entry, uint64 hart, uint64 arg)
 * - drop into S-mode at entry with a0 = hart, a1 = arg.
 * Never returns. */
    .globl stub_enter_s
stub_enter_s:
    mv      t1, a1
    mv      t2, a2
    csrw    mepc, a0
    li      t0, 0x2880          /* MPP = S (bit 11),     */
    csrw    mstatus, t0         /* MPIE (bit 7), FS =   */
                                /* Initial (bit 13),    */
                                /* as firmware hands S  */
                                /* mode over            */
    csrw    satp, zero
    mv      a0, t1
    mv      a1, t2
    mret

/* void stub_enter_m(uint64 entry, uint64 arg) - call the
 * flat side's worker trampoline in M-mode with a0 = arg,
 * interrupts masked (the worker's tenure, like the
 * aarch64 worker's DAIF-masked tenure).  The worker does
 * not return - it hands the hart back through the park
 * address - but a return is handled by the caller. */
    .globl stub_enter_m
stub_enter_m:
    mv      t0, a0
    mv      a0, a1
    csrci   mstatus, 8          /* MIE off */
    jalr    ra, t0, 0
    ret

/* ---------------------------------------------------------------- */
/* handing a hart back                                            */
/* ---------------------------------------------------------------- */

/* stub_park_reentry - the park address published in every
 * mailbox slot: an owner that is done with the hart (the
 * flat side's worker) jumps here.  Marks the hart stopped
 * and joins the park loop on a fresh stub stack. */
    .globl stub_park_reentry
stub_park_reentry:
    csrr    t0, mhartid
    la      t1, stub_hart_state
    add     t1, t1, t0
    li      t2, 1               /* SBI HSM state: stopped */
    sb      t2, 0(t1)
    fence
    j       stub_park_common

/* void stub_park_self(void) - the hart_stop path out of
 * the trap dispatch: abandon the trapped context and
 * join the park loop.  Never returns. */
    .globl stub_park_self
stub_park_self:
    csrr    t0, mhartid
stub_park_common:
    la      t1, stub_stacks
    slli    t2, t0, 14
    add     t1, t1, t2
    li      t2, 16384
    add     sp, t1, t2
    la      t1, stub_trap_stacks
    slli    t2, t0, 12
    add     t1, t1, t2
    li      t2, 4096
    add     t1, t1, t2
    csrw    mscratch, t1
    la      t1, stub_trap
    csrw    mtvec, t1
    mv      a0, t0
    tail    stub_park_loop

/* ---------------------------------------------------------------- */
/* the flat payload's launch and exit                             */
/* ---------------------------------------------------------------- */

/* void stub_flat_launch(void *bootinfo, uint64 payload,
 *                       uint64 stack_top)
 * Enter the payload the way the flat contract spells: a
 * call, the handoff in a0, a stack, a return address.
 * The payload's return lands in stub_flat_exit. */
    .globl stub_flat_launch
stub_flat_launch:
    mv      sp, a2
    mv      t0, a1
    la      ra, stub_flat_exit
    jr      t0

/* the machine's exit door is the test finisher the
 * harness's other riscv stubs use: 0x5555 ends the run
 * with success, (code << 16) | 0x3333 with that code */
stub_flat_exit:
    beqz    a0, 1f
    slli    a0, a0, 16
    li      t1, 0x3333
    or      a0, a0, t1
    li      t0, 0x100000
    sw      a0, 0(t0)
    j       2f
1:  li      t0, 0x100000
    li      t1, 0x5555
    sw      t1, 0(t0)
2:  wfi
    j       2b

/* void stub_finish(uint64 code) - the stub's own exit,
 * for a boot input so wrong the machine cannot be
 * partitioned as asked (the plan and image checks in C):
 * same finisher, same encoding */
    .globl stub_finish
stub_finish:
    beqz    a0, 1f
    slli    a0, a0, 16
    li      t1, 0x3333
    or      a0, a0, t1
    li      t0, 0x100000
    sw      a0, 0(t0)
    j       2f
1:  li      t0, 0x100000
    li      t1, 0x5555
    sw      t1, 0(t0)
2:  wfi
    j       2b

/* ---------------------------------------------------------------- */
/* per-hart stacks (referenced by name above)                     */
/* ---------------------------------------------------------------- */

    .bss
    .align 4
    .globl stub_stacks
stub_stacks:
    .skip 16384 * 8
    .globl stub_trap_stacks
stub_trap_stacks:
    .skip 4096 * 8
