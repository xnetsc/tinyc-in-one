/* tinycplat-ev x86_64 context switch, spinlock, entry trampoline
 * and sleep step.  Assembled by TCC's own assembler (AT&T syntax).
 *
 * The saved context of a flow is the callee-saved register set,
 * pushed on the flow's own stack; the flow struct keeps only the
 * stack pointer.  A fresh flow's frame is fabricated by
 * __tinycplat_ev_flow_setup so the same pop sequence lands in the
 * entry trampoline with fn in r12 and arg in r13.
 */

    .text

/* --- spinlock (xchg with a memory operand is always locked) --- */

    .globl __tinycplat_ev_lock
__tinycplat_ev_lock:
    movl $1, %eax
1:  xchg %eax, (%rdi)
    testl %eax, %eax
    jz 2f
    pause
    jmp 1b
2:  ret

    .globl __tinycplat_ev_unlock
__tinycplat_ev_unlock:
    movl $0, (%rdi)
    ret

/* --- context switch: (unsigned long *from_sp, *to_sp) --- */

    .globl __tinycplat_ev_switch
__tinycplat_ev_switch:
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp, (%rdi)
    mov (%rsi), %rsp
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    ret

/* --- fresh-flow entry: r12 = fn, r13 = arg --- */

    .globl __tinycplat_ev_flow_entry
__tinycplat_ev_flow_entry:
    mov %r12, %rdi
    mov %r13, %rsi
    call __tinycplat_ev_flow_main
1:  hlt
    jmp 1b

/* --- sleep step: entered masked, sleeps until an interrupt is
 *     taken, returns masked (see tinycplat-ev-x86_64.c) --- */

    .globl __tinycplat_ev_sleep_step
__tinycplat_ev_sleep_step:
    sti
    hlt
    cli
    ret
