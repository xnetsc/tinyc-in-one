/* tinycplat riscv64 trap entry glue.
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * mtvec points here in direct mode.  mscratch holds the address
 * of the library's static frame area while user code runs, so
 * the entry can swap sp with it and build struct tinycplat_regs
 * (see tinycplat.h: 31 named slots in x1..x31 order, then epc,
 * cause, tval, status) without touching any other state.  The C
 * dispatcher may edit the frame; the exit path writes epc back,
 * restores every register from the frame, and returns with mret
 * (emitted as its encoding: TCC's assembler has no mret
 * mnemonic).
 *
 * The frame area is 8192 bytes, 16-byte aligned, in BSS: the
 * frame struct occupies its first 280 bytes and the rest is
 * the stack the C dispatch runs on, sized for real C handler
 * chains (dispatcher -> common core -> user callback ->
 * library calls) whose frames are far fatter than the struct.
 */

    .text
    .globl __tinycplat_rv_trap
    .align 2
__tinycplat_rv_trap:
    csrrw sp, 0x340, sp      /* sp = frame area, old sp in mscratch */
    sd x1, 0(sp)
    sd x3, 16(sp)
    sd x4, 24(sp)
    sd x5, 32(sp)
    sd x6, 40(sp)
    sd x7, 48(sp)
    sd x8, 56(sp)
    sd x9, 64(sp)
    sd x10, 72(sp)
    sd x11, 80(sp)
    sd x12, 88(sp)
    sd x13, 96(sp)
    sd x14, 104(sp)
    sd x15, 112(sp)
    sd x16, 120(sp)
    sd x17, 128(sp)
    sd x18, 136(sp)
    sd x19, 144(sp)
    sd x20, 152(sp)
    sd x21, 160(sp)
    sd x22, 168(sp)
    sd x23, 176(sp)
    sd x24, 184(sp)
    sd x25, 192(sp)
    sd x26, 200(sp)
    sd x27, 208(sp)
    sd x28, 216(sp)
    sd x29, 224(sp)
    sd x30, 232(sp)
    sd x31, 240(sp)
    csrr x1, 0x340           /* interrupted sp */
    sd x1, 8(sp)
    csrw 0x340, sp           /* mscratch = frame area again */
    csrr x1, 0x341
    sd x1, 248(sp)
    csrr x1, 0x342
    sd x1, 256(sp)
    csrr x1, 0x343
    sd x1, 264(sp)
    csrr x1, 0x300
    sd x1, 272(sp)
    mv a0, sp                   /* frame */
    lui t0, 2                   /* 8192: run the C call on the */
    add sp, sp, t0              /* area's top */
    call __tinycplat_rv_dispatch
    lui t0, 2
    sub sp, sp, t0
    ld x1, 248(sp)
    csrw 0x341, x1
    /* restore x3..x31, then ra, then sp itself last; mscratch
     * still holds the frame area base from the entry path */
    ld x3, 16(sp)
    ld x4, 24(sp)
    ld x5, 32(sp)
    ld x6, 40(sp)
    ld x7, 48(sp)
    ld x8, 56(sp)
    ld x9, 64(sp)
    ld x10, 72(sp)
    ld x11, 80(sp)
    ld x12, 88(sp)
    ld x13, 96(sp)
    ld x14, 104(sp)
    ld x15, 112(sp)
    ld x16, 120(sp)
    ld x17, 128(sp)
    ld x18, 136(sp)
    ld x19, 144(sp)
    ld x20, 152(sp)
    ld x21, 160(sp)
    ld x22, 168(sp)
    ld x23, 176(sp)
    ld x24, 184(sp)
    ld x25, 192(sp)
    ld x26, 200(sp)
    ld x27, 208(sp)
    ld x28, 216(sp)
    ld x29, 224(sp)
    ld x30, 232(sp)
    ld x31, 240(sp)
    ld x1, 0(sp)                /* ra */
    ld sp, 8(sp)                /* interrupted sp, restored last */
    .long 0x30200073            /* mret */

    .bss
    .align 4
    .globl __tinycplat_rv_frame_area
__tinycplat_rv_frame_area:
    .skip 8192
