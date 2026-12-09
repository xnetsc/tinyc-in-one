/* Boot stub for the tinycplat-ev ws test on qemu's aarch64
 * virt machine (virtualization=on, two CPUs).  Same contract
 * as aarch64-stub.S - qemu loads this stub at 0x40080000
 * (-kernel) and the flat payload at 0x40100000, entering at
 * EL2, and the payload is entered at EL1 with the result
 * reported through semihosting SYS_EXIT - plus the second
 * CPU's start:
 *
 * Only this stub is ever at EL2, and an EL2 SMC is what
 * reaches qemu's PSCI, so the stub starts CPU 1 itself:
 * CPU 0 issues PSCI CPU_ON for CPU 1 with the entry point
 * at this stub's park loop, then drops to EL1 into the
 * payload as usual.  CPU 1 lands in the park loop at EL2
 * and spins on a mailbox at 0x40070000 (in RAM below the
 * stub, outside the payload image): word 0 = entry, word 1
 * = stack top, word 2 = go.  The payload fills entry/stack
 * and sets go; the parked CPU then exception-returns to
 * EL1 at the entry with the given stack.  (If a machine
 * started CPU 1 at _start directly, the aff0 != 0 path
 * falls into the same park loop.)
 */
    .text
    .globl _start
_start:
    mrs x9, mpidr_el1
    and x9, x9, #0xFF           /* aff0 */
    cbnz x9, park_el2
    mrs x10, cnthctl_el2
    orr x10, x10, #3            /* EL1PCTEN | EL1PCEN */
    msr cnthctl_el2, x10
    msr cntvoff_el2, xzr
    mov x10, #(1 << 31)         /* HCR_EL2.RW: EL1 is AArch64 */
    msr hcr_el2, x10
    /* PSCI CPU_ON(1, park_el2, 0) via SMC */
    ldr x0, =0xC4000003
    mov x1, #1
    adr x2, park_el2
    mov x3, xzr
    smc #0
    /* drop to EL1 into the payload */
    adr x10, at_el1
    msr elr_el2, x10
    mov x10, #0x3C5             /* SPSR: EL1h, D/A/I/F masked */
    msr spsr_el2, x10
    ldr x10, =0x40200000
    msr sp_el1, x10
    eret

park_el2:
    mrs x10, cnthctl_el2
    orr x10, x10, #3
    msr cnthctl_el2, x10
    msr cntvoff_el2, xzr
    mov x10, #(1 << 31)
    msr hcr_el2, x10
    ldr x9, =0x40070000         /* mailbox */
1:  ldr x10, [x9, #16]          /* go */
    cbz x10, 1b
    ldr x11, [x9, #8]           /* stack top */
    msr sp_el1, x11
    ldr x11, [x9, #0]           /* entry */
    msr elr_el2, x11
    mov x10, #0x3C5
    msr spsr_el2, x10
    eret

at_el1:
    ldr x10, =0x40200000
    mov sp, x10
    ldr x16, =0x40100000        /* payload base */
    adr x30, exit               /* the entry "returns" here */
    br x16

exit:
    ldr x1, =exit_params
    str x0, [x1, #8]            /* exit code = payload result */
    mov x0, #0x18               /* SYS_EXIT */
    hlt 0xf000                  /* semihosting trap */
1:  wfi
    b 1b

    .data
    .align 3
exit_params:
    .quad 0x20026               /* ADP_Stopped_ApplicationExit */
    .quad 0
