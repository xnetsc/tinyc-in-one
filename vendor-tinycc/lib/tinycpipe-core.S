/* tinycpipe-core.s - the domain switch core of the peer
 * seat's interrupt pipe (tinycsvc-pipe.h): one CPU, two
 * kernels, full-context hand-over.
 *
 * This file is the single source of the switch core.
 * The flat side assembles it from the library; the
 * service kernel carries the identical source as an
 * in-tree object (drivers/irqchip/irq-gic-tinycpipe-core.S,
 * from the pipe patch); the entry stub assembles it too,
 * for the tail blob it places in the pipe page.  The
 * peer1 acceptance asserts the copies agree.
 *
 * Two pieces:
 *
 *   tinycpipe_switch(page, self, trans_ttbr0, page_pa)
 *     Runs in the calling domain, under its own regime
 *     at its own addresses.  Saves the domain's full
 *     context (general registers, both stack pointers,
 *     the EL1 regime registers, the virtual timer, the
 *     whole FP/SIMD file) into its slot of the pipe
 *     page, marks the slot valid, adopts the transition
 *     TTBR0 when the caller passes one (the service
 *     domain does; the flat domain's own TTBR0 already
 *     maps the tail), and branches to the tail in the
 *     pipe page.  It never falls through: control
 *     leaves through the tail, and returns - as an
 *     ordinary function return into the caller - when
 *     the other domain switches back, which lands the
 *     CPU at this call's return address with this
 *     domain's context restored.
 *
 *   tinycpipe_tail (a position-independent blob)
 *     Placed in the pipe page by the entry stub and
 *     entered at the calling domain's address for the
 *     page.  It first re-derives its own execution at
 *     the page's physical address - an address both
 *     regimes map: the flat side by its identity map,
 *     the service side by the transition table - then
 *     crosses with translation OFF (the outgoing
 *     SCTLR with its enable bit cleared) while it
 *     exchanges the regime: the incoming domain's
 *     translation registers, memory attributes, vector
 *     base, thread pointers and timer state, a full
 *     TLB and instruction-cache maintenance, and the
 *     incoming domain's full SCTLR last.  The crossing
 *     cannot run under either domain's tables: the
 *     two regimes' table geometries are their own,
 *     and any window in which one domain's TCR
 *     already governs the other domain's tables
 *     leaves the tail's own next access mistranslated
 *     (measured on the first hand-over: the service
 *     kernel's 39-bit transition table walked under
 *     the flat side's 44-bit TCR faults on the root
 *     entry the wider walk reads first).  At this
 *     page's physical address a translation-off
 *     regime needs no table at all, so the exchange
 *     is geometry-free, for a boot-protocol context
 *     (entered with translation off, its translation
 *     registers meaningless zeros) exactly as for a
 *     live one.  From there it loads the incoming
 *     domain's registers out of its context slot
 *     (addressed by physical address, which the
 *     incoming regime also maps at that address) and
 *     erets into the saved resume point.
 *     For the service domain the TTBR0 loaded is the
 *     transition table, not the saved one: the pipe
 *     hook restores the saved TTBR0 itself once it is
 *     back on its own stacks.
 *
 * Callers run at EL1h with interrupts masked, and own
 * the GIC CPU-interface words around the call (the
 * interface is memory-mapped at addresses only the
 * running side can know); a resumed domain returns
 * with the mask state it saved.  The context layout
 * constants below are the pipe page's (tinycsvc-pipe.h);
 * the C sides assert them against the header.
 */

/* pipe page offsets (struct tinycpipe_page) */
#define PP_STATE        0x08
#define PP_KERN_VALID   0x0C
#define PP_FLAT_VALID   0x10
#define PP_TRANS_TTBR   0x80
#define PP_CTX          0x88
#define PP_TAIL         0xC00

/* context offsets (struct tinycpipe_ctx) */
#define CX_Q            0x100
#define CX_SP_EL1       0x300
#define CX_SP_EL0       0x308
#define CX_ELR          0x310
#define CX_SPSR         0x318
#define CX_SCTLR        0x320
#define CX_TCR          0x328
#define CX_TTBR0        0x330
#define CX_TTBR1        0x338
#define CX_MAIR         0x340
#define CX_VBAR         0x348
#define CX_TPIDR_EL1    0x350
#define CX_TPIDR_EL0    0x358
#define CX_CNTV_CTL     0x360
#define CX_CNTV_CVAL    0x368
#define CX_FPCR         0x370
#define CX_FPSR         0x378
#define CX_SIZE         0x3C0

    .text
    .globl tinycpipe_switch
#if defined(__ELF__)
    .type tinycpipe_switch, %function
#endif
/* void tinycpipe_switch(void *page (x0), unsigned self (w1),
 *                       uint64_t trans_ttbr0 (x2),
 *                       uint64_t page_pa (x3)) */
tinycpipe_switch:
    and x1, x1, #1
    /* x9/x10 are this code's scratch (the page, the
     * context): the caller's own values go through the
     * stack first, so what lands in the context is the
     * caller's register set untouched */
    stp x9, x10, [sp, #-16]!
    mov x9, x0
    add x10, x0, #PP_CTX
    cbz x1, 1f
    add x10, x10, #CX_SIZE
1:
    /* the general registers, x0 first: what is saved is
     * the caller's own register set, argument registers
     * included, so a resumed domain finds its call
     * exactly as it left it */
    stp x0, x1, [x10, #0]
    stp x2, x3, [x10, #16]
    stp x4, x5, [x10, #32]
    stp x6, x7, [x10, #48]
    str x8, [x10, #64]
    str x11, [x10, #88]
    stp x12, x13, [x10, #96]
    stp x14, x15, [x10, #112]
    stp x16, x17, [x10, #128]
    stp x18, x19, [x10, #144]
    stp x20, x21, [x10, #160]
    stp x22, x23, [x10, #176]
    stp x24, x25, [x10, #192]
    stp x26, x27, [x10, #208]
    stp x28, x29, [x10, #224]
    str x30, [x10, #240]
    ldp x11, x12, [sp], #16
    str x11, [x10, #72]
    str x12, [x10, #80]
    /* both stack pointers: the EL1 stack this call is
     * running on, and the EL0 stack of whoever the
     * domain had in user mode (the service domain's
     * processes live there) */
    mov x11, sp
    str x11, [x10, #CX_SP_EL1]
    .long 0xd538410b        /* mrs x11, sp_el0 */
    str x11, [x10, #CX_SP_EL0]
    /* the resume point: this call's return address, and
     * the caller's own processor state synthesised into
     * SPSR form (EL1h; the flags and the interrupt mask
     * as the caller holds them) */
    str x30, [x10, #CX_ELR]
    .long 0xd53b420b        /* mrs x11, nzcv */
    .long 0xd53b422c        /* mrs x12, daif */
    orr x11, x11, x12
    mov x13, #5
    orr x11, x11, x13
    str x11, [x10, #CX_SPSR]
    /* the EL1 regime */
    .long 0xd538100b        /* mrs x11, sctlr_el1 */
    str x11, [x10, #CX_SCTLR]
    .long 0xd538204b        /* mrs x11, tcr_el1 */
    str x11, [x10, #CX_TCR]
    .long 0xd538200b        /* mrs x11, ttbr0_el1 */
    str x11, [x10, #CX_TTBR0]
    .long 0xd538202b        /* mrs x11, ttbr1_el1 */
    str x11, [x10, #CX_TTBR1]
    .long 0xd538a20b        /* mrs x11, mair_el1 */
    str x11, [x10, #CX_MAIR]
    .long 0xd538c00b        /* mrs x11, vbar_el1 */
    str x11, [x10, #CX_VBAR]
    .long 0xd538d08b        /* mrs x11, tpidr_el1 */
    str x11, [x10, #CX_TPIDR_EL1]
    .long 0xd53bd04b        /* mrs x11, tpidr_el0 */
    str x11, [x10, #CX_TPIDR_EL0]
    .long 0xd53be32b        /* mrs x11, cntv_ctl_el0 */
    str x11, [x10, #CX_CNTV_CTL]
    .long 0xd53be34b        /* mrs x11, cntv_cval_el0 */
    str x11, [x10, #CX_CNTV_CVAL]
    /* the whole FP/SIMD file: a frozen domain's floats
     * are its user processes' live state, and the other
     * domain's arithmetic must never reach them */
    .long 0xad080540        /* stp q0, q1, [x10, #CX_Q] */
    .long 0xad090d42        /* stp q2, q3, [x10, #CX_Q + 0x20] */
    .long 0xad0a1544        /* stp q4, q5, [x10, #CX_Q + 0x40] */
    .long 0xad0b1d46        /* stp q6, q7, [x10, #CX_Q + 0x60] */
    .long 0xad0c2548        /* stp q8, q9, [x10, #CX_Q + 0x80] */
    .long 0xad0d2d4a        /* stp q10, q11, [x10, #CX_Q + 0xA0] */
    .long 0xad0e354c        /* stp q12, q13, [x10, #CX_Q + 0xC0] */
    .long 0xad0f3d4e        /* stp q14, q15, [x10, #CX_Q + 0xE0] */
    .long 0xad104550        /* stp q16, q17, [x10, #CX_Q + 0x100] */
    .long 0xad114d52        /* stp q18, q19, [x10, #CX_Q + 0x120] */
    .long 0xad125554        /* stp q20, q21, [x10, #CX_Q + 0x140] */
    .long 0xad135d56        /* stp q22, q23, [x10, #CX_Q + 0x160] */
    .long 0xad146558        /* stp q24, q25, [x10, #CX_Q + 0x180] */
    .long 0xad156d5a        /* stp q26, q27, [x10, #CX_Q + 0x1A0] */
    .long 0xad16755c        /* stp q28, q29, [x10, #CX_Q + 0x1C0] */
    .long 0xad177d5e        /* stp q30, q31, [x10, #CX_Q + 0x1E0] */
    mrs x11, fpcr
    str x11, [x10, #CX_FPCR]
    mrs x11, fpsr
    str x11, [x10, #CX_FPSR]
    /* publish the slot: valid[self] = 1 (the flat word
     * sits one word above the service word) */
    mov w11, #1
    add x12, x9, #PP_FLAT_VALID
    .long 0xcb01098c        /* sub x12, x12, x1, lsl #2 */
    str w11, [x12]
    dsb sy
    /* the transition TTBR0, when the caller runs the
     * tail under it (the service domain): the tail's
     * physical address must be fetchable under this
     * domain's regime too, before the regime exchange */
    cbz x2, 2f
    .long 0xd5182002        /* msr ttbr0_el1, x2 */
    isb
2:
    /* enter the tail with: x0 = the peer context at
     * this domain's address for the page, x1 = the
     * page's physical address, x2 = the peer slot */
    eor x12, x1, #1
    add x0, x9, #PP_CTX
    cbz x12, 3f
    add x0, x0, #CX_SIZE
3:
    mov x1, x3
    mov x2, x12
    add x11, x9, #PP_TAIL
    br x11
#if defined(__ELF__)
    .size tinycpipe_switch, . - tinycpipe_switch
#endif

/* -------------------------------------------------- */
/* the tail blob: copied into the pipe page at PP_TAIL */
/* by the entry stub; position-independent throughout. */
/* Entered with x0 = peer ctx (calling domain's         */
/* address), x1 = page physical address, x2 = peer     */
/* slot.  Never returns.                                */
/* -------------------------------------------------- */
    .globl tinycpipe_tail
    .globl tinycpipe_tail_end
tinycpipe_tail:
    /* execution moves to the page's physical address:
     * adr gives this code's address in the calling
     * domain; the page's own address in that domain is
     * the context pointer less the context's offset,
     * and the difference is the delta to physical */
    mov w13, #CX_SIZE
    add x14, x2, #0                 /* peer slot */
    .long 0x9b0d7dcf        /* madd x15, x14, x13, xzr (peer * CX_SIZE) */
    add x15, x15, #PP_CTX           /* ctx offset */
    sub x16, x0, x15                /* page, caller's address */
    sub x17, x16, x1                /* delta: VA - PA */
    .long 0x10000072        /* adr x18, .Ltail_at_pa */
    sub x18, x18, x17
    br x18
.Ltail_at_pa:
    /* running at the physical address now.  x10 = the
     * peer context, physically addressed */
    add x10, x1, #PP_CTX
    .long 0x9b0d29ca        /* madd x10, x14, x13, x10 */
    /* the crossing runs with translation off (see the
     * header): the outgoing SCTLR with the enable bit
     * cleared goes in first, the incoming domain's
     * full SCTLR last; between the two, no access of
     * this code's translates through either domain's
     * tables, so the exchange below cannot die on a
     * table geometry that is not its own */
    .long 0xd538100b        /* mrs x11, sctlr_el1 */
    and x12, x11, #1
    eor x11, x11, x12
    .long 0xd518100b        /* msr sctlr_el1, x11 */
    .long 0xd5033fdf        /* isb */
    /* the incoming regime (its SCTLR held back for
     * the last step): the translation control and
     * tables, attributes, vectors, thread pointers,
     * the virtual timer */
    ldr x11, [x10, #CX_TCR]
    .long 0xd518204b        /* msr tcr_el1, x11 */
    ldr x11, [x10, #CX_TTBR1]
    .long 0xd518202b        /* msr ttbr1_el1, x11 */
    ldr x11, [x10, #CX_TTBR0]
    .long 0xf10005df        /* cmp x14, #1 */
    bne 2f
    ldr x11, [x1, #PP_TRANS_TTBR]
2:
    .long 0xd518200b        /* msr ttbr0_el1, x11 */
    ldr x11, [x10, #CX_MAIR]
    .long 0xd518a20b        /* msr mair_el1, x11 */
    ldr x11, [x10, #CX_VBAR]
    .long 0xd518c00b        /* msr vbar_el1, x11 */
    ldr x11, [x10, #CX_TPIDR_EL1]
    .long 0xd518d08b        /* msr tpidr_el1, x11 */
    ldr x11, [x10, #CX_TPIDR_EL0]
    .long 0xd51bd04b        /* msr tpidr_el0, x11 */
    ldr x11, [x10, #CX_CNTV_CTL]
    .long 0xd51be32b        /* msr cntv_ctl_el0, x11 */
    ldr x11, [x10, #CX_CNTV_CVAL]
    .long 0xd51be34b        /* msr cntv_cval_el0, x11 */
    .long 0xd508871f        /* tlbi vmalle1 */
    dsb nsh
    isb
    /* the incoming SCTLR: from here the code runs
     * under the incoming regime - at this same
     * physical address, which that regime also maps
     * (identity on the flat side, the transition
     * table on the service side) */
    ldr x11, [x10, #CX_SCTLR]
    .long 0xd518100b        /* msr sctlr_el1, x11 */
    isb
    .long 0xd508751f        /* ic iallu */
    isb
    /* the FP/SIMD file */
    .long 0xad480540        /* ldp q0, q1, [x10, #0x100] */
    .long 0xad490d42        /* ldp q2, q3, [x10, #0x100 + 0x20] */
    .long 0xad4a1544        /* ldp q4, q5, [x10, #0x100 + 0x40] */
    .long 0xad4b1d46        /* ldp q6, q7, [x10, #0x100 + 0x60] */
    .long 0xad4c2548        /* ldp q8, q9, [x10, #0x100 + 0x80] */
    .long 0xad4d2d4a        /* ldp q10, q11, [x10, #0x100 + 0xA0] */
    .long 0xad4e354c        /* ldp q12, q13, [x10, #0x100 + 0xC0] */
    .long 0xad4f3d4e        /* ldp q14, q15, [x10, #0x100 + 0xE0] */
    .long 0xad504550        /* ldp q16, q17, [x10, #0x100 + 0x100] */
    .long 0xad514d52        /* ldp q18, q19, [x10, #0x100 + 0x120] */
    .long 0xad525554        /* ldp q20, q21, [x10, #0x100 + 0x140] */
    .long 0xad535d56        /* ldp q22, q23, [x10, #0x100 + 0x160] */
    .long 0xad546558        /* ldp q24, q25, [x10, #0x100 + 0x180] */
    .long 0xad556d5a        /* ldp q26, q27, [x10, #0x100 + 0x1A0] */
    .long 0xad56755c        /* ldp q28, q29, [x10, #0x100 + 0x1C0] */
    .long 0xad577d5e        /* ldp q30, q31, [x10, #0x100 + 0x1E0] */
    ldr x11, [x10, #CX_FPCR]
    msr fpcr, x11
    ldr x11, [x10, #CX_FPSR]
    msr fpsr, x11
    /* the stack pointers and the exception resume */
    ldr x11, [x10, #CX_SP_EL0]
    .long 0xd518410b        /* msr sp_el0, x11 */
    /* the EL1 stack pointer is restored by moving it
     * into the live SP, not by a system-register
     * write: SP_EL1 is an EL2-and-above register
     * (S3_4), and an msr to it from EL1 - where both
     * domains and this tail run - is undefined.  The
     * tail executes at EL1h, on SP_EL1 itself, so the
     * move IS the restore; the tail uses no stack
     * from here to the eret, and the incoming domain
     * resumes on the stack this sets. */
    ldr x11, [x10, #CX_SP_EL1]
    mov sp, x11
    ldr x11, [x10, #CX_ELR]
    .long 0xd518402b        /* msr elr_el1, x11 */
    ldr x11, [x10, #CX_SPSR]
    .long 0xd518400b        /* msr spsr_el1, x11 */
    /* the general registers, the context pointer's own
     * register consumed by its final load */
    ldp x11, x12, [x10, #88]
    ldp x13, x14, [x10, #104]
    ldp x15, x16, [x10, #120]
    ldp x17, x18, [x10, #136]
    ldp x19, x20, [x10, #152]
    ldp x21, x22, [x10, #168]
    ldp x23, x24, [x10, #184]
    ldp x25, x26, [x10, #200]
    ldp x27, x28, [x10, #216]
    ldp x29, x30, [x10, #232]
    ldp x3, x4, [x10, #24]
    ldp x5, x6, [x10, #40]
    ldp x7, x8, [x10, #56]
    ldr x9, [x10, #72]
    ldr x0, [x10, #0]
    ldr x1, [x10, #8]
    ldr x2, [x10, #16]
    ldr x10, [x10, #80]
    .long 0xd69f03e0        /* eret */
tinycpipe_tail_end:
