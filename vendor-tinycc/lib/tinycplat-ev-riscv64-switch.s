/* tinycplat-ev riscv64 context switch, spinlock, entry trampoline,
 * FP save/restore and sleep step.  Assembled by TCC's own assembler.
 *
 * The saved context of a flow is ra and s0-s11, pushed on the flow's
 * own stack; the flow struct keeps only the stack pointer (plus the
 * FP callee-saved set, saved separately into the struct by the
 * __tinycplat_ev_fp_*_regs helpers when the F extension is live).
 * A fresh flow's frame is fabricated by __tinycplat_ev_flow_setup
 * so the same load sequence lands in the entry trampoline with fn
 * in s2 and arg in s3.
 */

    .text

/* --- spinlock --- */

    .globl __tinycplat_ev_lock
__tinycplat_ev_lock:
    li t0, 1
1:  amoswap.w.aq t1, t0, (a0)
    bnez t1, 1b
    ret

    .globl __tinycplat_ev_unlock
__tinycplat_ev_unlock:
    amoswap.w.rl zero, zero, (a0)
    ret

/* --- context switch: (unsigned long *from_sp, *to_sp) --- */

    .globl __tinycplat_ev_switch
__tinycplat_ev_switch:
    addi sp, sp, -112
    sd ra, 0(sp)
    sd s0, 8(sp)
    sd s1, 16(sp)
    sd s2, 24(sp)
    sd s3, 32(sp)
    sd s4, 40(sp)
    sd s5, 48(sp)
    sd s6, 56(sp)
    sd s7, 64(sp)
    sd s8, 72(sp)
    sd s9, 80(sp)
    sd s10, 88(sp)
    sd s11, 96(sp)
    sd sp, 0(a0)
    ld sp, 0(a1)
    ld ra, 0(sp)
    ld s0, 8(sp)
    ld s1, 16(sp)
    ld s2, 24(sp)
    ld s3, 32(sp)
    ld s4, 40(sp)
    ld s5, 48(sp)
    ld s6, 56(sp)
    ld s7, 64(sp)
    ld s8, 72(sp)
    ld s9, 80(sp)
    ld s10, 88(sp)
    ld s11, 96(sp)
    addi sp, sp, 112
    ret

/* --- fresh-flow entry: s2 = fn, s3 = arg --- */

    .globl __tinycplat_ev_flow_entry
__tinycplat_ev_flow_entry:
    mv a0, s2
    mv a1, s3
    call __tinycplat_ev_flow_main
1:  wfi
    j 1b

/* --- FP callee-saved (fs0-fs11) to/from the flow struct's fp[]
 *     array, which starts at offset 8 in struct tinycplat_flow --- */

    .globl __tinycplat_ev_fp_save_regs
__tinycplat_ev_fp_save_regs:
    fsd fs0, 8(a0)
    fsd fs1, 16(a0)
    fsd fs2, 24(a0)
    fsd fs3, 32(a0)
    fsd fs4, 40(a0)
    fsd fs5, 48(a0)
    fsd fs6, 56(a0)
    fsd fs7, 64(a0)
    fsd fs8, 72(a0)
    fsd fs9, 80(a0)
    fsd fs10, 88(a0)
    fsd fs11, 96(a0)
    ret

    .globl __tinycplat_ev_fp_restore_regs
__tinycplat_ev_fp_restore_regs:
    fld fs0, 8(a0)
    fld fs1, 16(a0)
    fld fs2, 24(a0)
    fld fs3, 32(a0)
    fld fs4, 40(a0)
    fld fs5, 48(a0)
    fld fs6, 56(a0)
    fld fs7, 64(a0)
    fld fs8, 72(a0)
    fld fs9, 80(a0)
    fld fs10, 88(a0)
    fld fs11, 96(a0)
    ret

/* --- sstatus.FS (bits 14:13), for the FP switch decision --- */

    .globl __tinycplat_ev_fs
__tinycplat_ev_fs:
    csrr a0, 0x100
    srli a0, a0, 13
    andi a0, a0, 3
    ret

/* --- sleep step: WFI wakes on a pending enabled interrupt even
 *     with mstatus.MIE clear (see tinycplat-ev-riscv64.c) --- */

    .globl __tinycplat_ev_sleep_step
__tinycplat_ev_sleep_step:
    wfi
    ret
