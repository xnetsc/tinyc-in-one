/* Boot stub for the tinycplat tests on qemu's aarch64 virt
 * machine.  qemu loads this stub at 0x40080000 (-kernel) and the
 * flat payload at 0x40100000 (-device loader); it enters the
 * stub at EL2.
 *
 * The flat loading contract wants the payload entered at EL1
 * with the image reachable at its base and a valid stack, the
 * way a function is called.  The stub arranges exactly that:
 * at EL2 it opens the EL1 physical timer to EL1 (CNTHCTL_EL2),
 * drops to EL1 (ERET with SPSR_EL2 = EL1h) and branches to the
 * payload base with x30 = the exit path.  The payload's result
 * (w0) is reported through semihosting SYS_EXIT, so qemu exits
 * with the payload's own return value.
 */
    .text
    .globl _start
_start:
    mrs x9, CurrentEL
    cmp x9, #8              /* EL2 */
    b.eq at_el2
    cmp x9, #4              /* EL1: nothing to drop */
    b.eq at_el1
1:  wfi                     /* EL3/EL0: not a supported entry */
    b 1b

at_el2:
    mrs x10, cnthctl_el2
    orr x10, x10, #3        /* EL1PCTEN | EL1PCEN */
    msr cnthctl_el2, x10
    msr cntvoff_el2, xzr
    mov x10, #(1 << 31)     /* HCR_EL2.RW: EL1 is AArch64 */
    msr hcr_el2, x10
    adr x10, at_el1
    msr elr_el2, x10
    mov x10, #0x3C5         /* SPSR: EL1h, D/A/I/F masked */
    msr spsr_el2, x10
    ldr x10, =0x40200000
    msr sp_el1, x10
    eret

at_el1:
    mov x10, #(3 << 20)     /* CPACR_EL1.FPEN: FP/SIMD does not
                               trap at EL1 - part of the mode the
                               compiled C code assumes (variadic
                               prologues store q0-q7) */
    msr cpacr_el1, x10
    ldr x10, =0x40200000
    mov sp, x10
    ldr x16, =0x40100000    /* payload base */
    adr x30, exit           /* the entry "returns" here */
    br x16

exit:
    ldr x1, =exit_params
    str x0, [x1, #8]        /* exit code = payload result */
    mov x0, #0x18           /* SYS_EXIT */
    hlt 0xf000              /* semihosting trap */
1:  wfi
    b 1b

    .data
    .align 3
exit_params:
    .quad 0x20026           /* ADP_Stopped_ApplicationExit */
    .quad 0
