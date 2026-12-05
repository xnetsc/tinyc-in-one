/* Boot stub for the tinycvirt SBI test on qemu's riscv64
 * virt machine.  With -bios default, OpenSBI is the
 * firmware: it takes the -kernel image in M mode and hands
 * over to it in HS mode at 0x80200000 - with its stack
 * pointer still aimed into the firmware's own PMP-protected
 * scratch area, where the payload's first stack store would
 * fault.  This stub is that -kernel image: its only job is
 * to give the payload a stack of its own before any compiled
 * code runs.  The flat payload is loaded at 0x80210000
 * (-device loader); its stack top is 0x80300000.  a0/a1
 * (hart id, DTB) pass through untouched.
 */
    .text
    .globl _start
_start:
    li sp, 0x80300000
    li t0, 0x80210000
    jr t0
