/* Boot stub and monitor glue for the tinycvirt SMC test on
 * qemu's aarch64 virt machine with secure=on.  The stub is
 * the machine's firmware (-bios): qemu starts it at EL3 at
 * address 0, which is the only entry that reaches EL3 - a
 * -kernel image is entered at EL1/EL2 instead.  The flat
 * payload is loaded at 0x40100000 (-device loader).
 *
 * The payload is the monitor-side test: it registers its SMC
 * handler with the library.  The stub installs its own
 * vector table in VBAR_EL3 and publishes its enter-world
 * entry point in a fixed pointer table at 0x400FF000; the
 * payload publishes the library's SMC dispatch entry in the
 * same table before the first SMC can occur, and the entry
 * below reaches it through the table.  One FID,
 * 0x840000F2, never reaches the dispatch: the entry
 * intercepts it as the payload's exit request (the code is
 * in x1) and takes the semihosting exit at EL3, because a
 * semihosting trap from the non-secure world does not reach
 * qemu.  The table's synchronous slots (current EL and
 * lower-EL AArch64) run the SMC entry below, which is the
 * monitor glue the library's frame type is shaped for: pack
 * the incoming world into a struct tinycvirt_a64_smc_frame
 * (x[31], sp, elr, spsr, esr, world - 288 bytes), call the
 * dispatch entry, then exception-return with exactly the
 * frame it is handed; on a SWITCH answer the frame already
 * holds the other world's context, so the glue first flips
 * SCR_EL3.NS to the frame's world.  __smc_enter_world(frame)
 * performs the payload's initial one-way drop into a
 * prepared world the same way.
 *
 * Exit is semihosting SYS_EXIT with the payload's result;
 * the parameter block lives in RAM at 0x400FF010 (the stub
 * image itself is firmware ROM and cannot hold it).
 */
    .text
    .globl _start
_start:
    mrs x9, CurrentEL
    cmp x9, #12             /* EL3 */
    b.ne hang
    ldr x10, =0x40300000
    mov sp, x10
    mov x10, #0x400         /* SCR_EL3: RW (lower ELs AArch64) */
    msr scr_el3, x10
    ldr x10, =__smc_vectors
    msr vbar_el3, x10
    ldr x9, =0x400FF000     /* the stub/payload hand-off table */
    ldr x10, =__smc_enter_world
    str x10, [x9, #8]
    ldr x16, =0x40100000    /* payload base */
    adr x30, exit           /* the entry "returns" here */
    br x16

    .globl __test_exit
__test_exit:
    ldr x1, =0x400FF010     /* semihosting parameter block */
    str x0, [x1, #8]        /* exit code */
exit:
    ldr x1, =0x400FF010
    ldr x0, =0x20026        /* ADP_Stopped_ApplicationExit */
    str x0, [x1]
    mov x0, #0x18           /* SYS_EXIT */
    hlt 0xf000              /* semihosting trap */
hang:
    wfi
    b hang

/* enter a prepared world: x0 = struct tinycvirt_a64_smc_frame* */
    .globl __smc_enter_world
__smc_enter_world:
    ldr x9, [x0, #280]      /* world */
    mrs x10, scr_el3
    bfi x10, x9, #0, #1     /* SCR.NS = frame.world */
    msr scr_el3, x10
    ldr x9, [x0, #248]
    msr sp_el1, x9
    ldr x9, [x0, #256]
    msr elr_el3, x9
    ldr x9, [x0, #264]
    msr spsr_el3, x9
    ldp x1, x2, [x0, #8]
    ldp x3, x4, [x0, #24]
    ldp x5, x6, [x0, #40]
    ldp x7, x8, [x0, #56]
    ldp x9, x10, [x0, #72]
    ldp x11, x12, [x0, #88]
    ldp x13, x14, [x0, #104]
    ldp x15, x16, [x0, #120]
    ldp x17, x18, [x0, #136]
    ldp x19, x20, [x0, #152]
    ldp x21, x22, [x0, #168]
    ldp x23, x24, [x0, #184]
    ldp x25, x26, [x0, #200]
    ldp x27, x28, [x0, #216]
    ldp x29, x30, [x0, #232]
    ldr x0, [x0, #0]
    eret

/* --- the EL3 vector table --- */

    .align 11
    .globl __smc_vectors
__smc_vectors:
    .rept 4                 /* current EL, SP0 */
    b hang_slot
    .rept 31
    nop
    .endr
    .endr
    b smc_entry             /* current EL, SPx: sync */
    .rept 31
    nop
    .endr
    .rept 3                 /* current EL: IRQ / FIQ / SError */
    b hang_slot
    .rept 31
    nop
    .endr
    .endr
    b smc_entry             /* lower EL AArch64: sync (SMC) */
    .rept 31
    nop
    .endr
    .rept 3                 /* lower EL: IRQ / FIQ / SError */
    b hang_slot
    .rept 31
    nop
    .endr
    .endr
    .rept 4                 /* lower EL AArch32 */
    b hang_slot
    .rept 31
    nop
    .endr
    .endr

hang_slot:
    b hang

smc_entry:
    sub sp, sp, #288
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x19, [sp, #144]
    stp x20, x21, [sp, #160]
    stp x22, x23, [sp, #176]
    stp x24, x25, [sp, #192]
    stp x26, x27, [sp, #208]
    stp x28, x29, [sp, #224]
    str x30, [sp, #240]
    mrs x9, sp_el1
    str x9, [sp, #248]
    mrs x9, elr_el3
    str x9, [sp, #256]
    mrs x9, spsr_el3
    str x9, [sp, #264]
    mrs x9, esr_el3
    str x9, [sp, #272]
    mrs x9, scr_el3
    and x9, x9, #1          /* NS: 1 = non-secure world */
    str x9, [sp, #280]
    mov x0, sp
    ldr w9, [sp, #0]        /* the incoming FID */
    ldr x10, =0x840000F2    /* the stub's exit request: the */
    cmp w9, w10             /* code is in the frame's x[1]  */
    b.eq smc_exit
    ldr x9, =0x400FF000     /* dispatch entry, published by */
    ldr x9, [x9, #16]       /* the payload before any SMC   */
    blr x9
    cmp w0, #1              /* TINYCVIRT_A64_SMC_SWITCH */
    b.ne smc_resume
    ldr x9, [sp, #280]      /* the target world */
    mrs x10, scr_el3
    bfi x10, x9, #0, #1
    msr scr_el3, x10
smc_resume:
    ldr x9, [sp, #248]
    msr sp_el1, x9
    ldr x9, [sp, #256]
    msr elr_el3, x9
    ldr x9, [sp, #264]
    msr spsr_el3, x9
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x19, [sp, #144]
    ldp x20, x21, [sp, #160]
    ldp x22, x23, [sp, #176]
    ldp x24, x25, [sp, #192]
    ldp x26, x27, [sp, #208]
    ldp x28, x29, [sp, #224]
    ldr x30, [sp, #240]
    add sp, sp, #288
    eret

smc_exit:
    ldr x0, [sp, #8]        /* the exit code */
    b __test_exit
