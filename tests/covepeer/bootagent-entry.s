/* bootagent-entry.s - entry for the CoVE peer seat's boot
 * agent (riscv64).
 *
 * The agent is the machine's -kernel image: QEMU loads it,
 * OpenSBI (fw_dynamic) enters it in S-mode (HS on this hart)
 * with a0 = boot hart id and a1 = the machine device tree,
 * the ordinary payload entry contract.
 *
 * Which hart that is, is OpenSBI's cold-boot lottery, not
 * a machine property: the first hart to reach OpenSBI's
 * lottery wins and the rest wait for HSM.  The partition
 * this agent draws is stated for a fixed flat hart (0),
 * so an agent entered on any other hart hands itself to
 * hart 0 first - HSM hart_start with the machine tree as
 * the opaque argument - and stops.  The hart-0 instance
 * then runs the whole flow below; the seat's hart numbers
 * are exact on every boot, not the lottery's.
 *
 * OpenSBI leaves no usable stack contract for its payload,
 * so the hart-0 path takes the stack from the agent's own
 * array before anything else, saves the entry registers,
 * clears .bss and calls agent_main.  The agent never
 * returns.
 */

    .text
    .globl _start
_start:
    beqz  a0, hart0_path
    /* entered on a non-zero hart: pass the agent (and the
     * machine tree, as the HSM opaque argument) to hart 0,
     * then stop this hart */
    mv    t1, a1
    li    a0, 0
    li    a1, 0xE1000000        /* the agent's own entry */
    mv    a2, t1
    li    a6, 0                 /* HSM fid 0: hart_start */
    li    a7, 0x48534D          /* HSM */
    ecall
    li    a6, 1                 /* HSM fid 1: hart_stop */
    li    a7, 0x48534D
    ecall
park:
    wfi
    j     park
hart0_path:
    lla   sp, agent_stack_top
    mv    s0, a0
    mv    s1, a1
    lla   t0, __bss_start
    lla   t1, _end
1:  bgeu  t0, t1, 2f
    sb    zero, 0(t0)
    addi  t0, t0, 1
    j     1b
2:  mv    a0, s0
    mv    a1, s1
    call  agent_main
3:  j     3b

    .bss
    .align 4
agent_stack:
    .space 65536
agent_stack_top:
