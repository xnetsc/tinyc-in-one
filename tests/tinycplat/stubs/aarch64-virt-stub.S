/* Boot stub for the tinycvirt tests on qemu's aarch64 virt
 * machine: the EL2-retaining counterpart of aarch64-stub.S.
 * qemu loads this stub at 0x40080000 (-kernel) and the flat
 * payload at 0x40100000 (-device loader); it enters the stub
 * at EL2.
 *
 * The virtualization tests run the payload AT EL2 (it is the
 * hypervisor), so unlike the tinycplat stub there is no drop:
 * the stub sets an EL2 stack and branches to the payload base
 * with x30 = the exit path.  The stack top is 0x40400000,
 * above the payload's whole memory image (file bytes plus
 * .bss): the payload's page-table pools put its image span
 * past 0x40200000, and the start shim zeroes .bss with the
 * stack live, so the stack must not sit inside the span.
 * The payload's result (w0) is reported through semihosting
 * SYS_EXIT from EL2, so qemu exits with the payload's own
 * return value.
 */
    .text
    .globl _start
_start:
    mrs x9, CurrentEL
    cmp x9, #8              /* EL2 */
    b.ne 1f
    ldr x10, =0x40400000
    mov sp, x10
    ldr x16, =0x40100000    /* payload base */
    adr x30, exit           /* the entry "returns" here */
    br x16
1:  wfi                     /* not entered at EL2: not supported */
    b 1b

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
