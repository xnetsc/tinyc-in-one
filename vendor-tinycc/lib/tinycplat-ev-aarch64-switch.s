/* tinycplat-ev aarch64 context switch, spinlock, entry trampoline,
 * FP save/restore and sleep step.  Assembled by TCC's own assembler.
 *
 * The saved context of a flow is x19-x30, pushed on the flow's own
 * stack; the flow struct keeps only the stack pointer (plus the FP
 * callee-saved set, saved separately into the struct by the
 * __tinycplat_ev_fp_*_regs helpers when FP is enabled).  A fresh
 * flow's frame is fabricated by __tinycplat_ev_flow_setup so the
 * same load sequence lands in the entry trampoline with fn in x19
 * and arg in x20.
 */

    .text

/* --- spinlock --- */

    .globl __tinycplat_ev_lock
__tinycplat_ev_lock:
1:  .long 0x885FFC01        /* ldaxr w1, [x0] (TCC asm lacks it) */
    cbnz w1, 1b
    mov w1, #1
    .long 0x8802FC01        /* stlxr w2, w1, [x0] */
    cbnz w2, 1b
    ret

    .globl __tinycplat_ev_unlock
__tinycplat_ev_unlock:
    .long 0x889FFC1F        /* stlr wzr, [x0] (TCC asm lacks it) */
    ret

/* --- context switch: (unsigned long *from_sp, *to_sp) --- */

    .globl __tinycplat_ev_switch
__tinycplat_ev_switch:
    sub sp, sp, #96
    stp x19, x20, [sp, #0]
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]
    mov x9, sp
    str x9, [x0]
    ldr x9, [x1]
    mov sp, x9
    ldp x19, x20, [sp, #0]
    ldp x21, x22, [sp, #16]
    ldp x23, x24, [sp, #32]
    ldp x25, x26, [sp, #48]
    ldp x27, x28, [sp, #64]
    ldp x29, x30, [sp, #80]
    add sp, sp, #96
    ret

/* --- fresh-flow entry: x19 = fn, x20 = arg --- */

    .globl __tinycplat_ev_flow_entry
__tinycplat_ev_flow_entry:
    mov x0, x19
    mov x1, x20
    bl __tinycplat_ev_flow_main
1:  wfi
    b 1b

/* --- FP callee-saved (d8-d15) to/from the flow struct's fp[]
 *     array, which starts at offset 8 in struct tinycplat_flow --- */

    .globl __tinycplat_ev_fp_save_regs
__tinycplat_ev_fp_save_regs:
    stp d8, d9, [x0, #8]
    stp d10, d11, [x0, #24]
    stp d12, d13, [x0, #40]
    stp d14, d15, [x0, #56]
    ret

    .globl __tinycplat_ev_fp_restore_regs
__tinycplat_ev_fp_restore_regs:
    ldp d8, d9, [x0, #8]
    ldp d10, d11, [x0, #24]
    ldp d12, d13, [x0, #40]
    ldp d14, d15, [x0, #56]
    ret

/* --- CPACR_EL1 read for the FP-save decision (the platform
 *     ops export the DAIF read but no CPACR read) --- */

    .globl __tinycplat_cpacr_read
__tinycplat_cpacr_read:
    .long 0xD5381040        /* mrs x0, cpacr_el1 */
    ret

/* --- sleep step: WFI wakes on a pending interrupt even while
 *     delivery is masked (see tinycplat-ev-aarch64.c) --- */

    .globl __tinycplat_ev_sleep_step
__tinycplat_ev_sleep_step:
    wfi
    ret
