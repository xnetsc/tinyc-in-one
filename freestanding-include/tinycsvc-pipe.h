/* tinycsvc-pipe.h - the interrupt pipe of the peer seat's
 * second phase: one CPU, two kernels.
 *
 * In the peer seat's first phase the flat program and the
 * service Linux run side by side on their own CPUs.  In this
 * phase the same two operating systems share ONE CPU: the
 * service kernel carries an interrupt pipe - a small hook
 * in its interrupt controller's dispatch, plus a context
 * switch core both sides share - and the flat program runs
 * as a co-kernel domain on the same processor.  An
 * interrupt whose line belongs to the flat domain is
 * consumed by the pipe: the kernel completes the line and
 * switches the CPU to the flat domain's saved context.
 * The flat domain yields the CPU back from its normal
 * flow, through the same switch core.  Neither side is
 * the other's hypervisor; the pipe moves no data and
 * decides nothing - it only hands the processor over.
 *
 * The channel between the domains is the wire protocol
 * of tinycsvc-proto.h, word for word the first phase's
 * contract: same window, same ledger, same doorbells -
 * the doorbells are the pipe's own lines.
 *
 * Everything both sides must agree on lives in one page
 * of the shared ledger region (the "pipe page"), whose
 * layout this header is the only definition of: the two
 * domain contexts (full register state - a frozen domain
 * resumes exactly where it stopped, floating point
 * included), the hand-over counters both sides publish
 * as the pipe's measured evidence, and the state word
 * the hand-over protocol runs on.  The page sits at a
 * fixed offset inside the ledger region, so each side
 * finds it from the addresses it already has: the flat
 * side from the peer descriptor, the service side from
 * its device tree.
 *
 * Pipe lines (aarch64, GIC interrupt ids): the flat
 * domain's own lines - its physical timer (PPI 30, the
 * platform tick line), the channel doorbell toward the
 * flat side and the resource doorbell.  The doorbell
 * toward the service is NOT a pipe line: it is the
 * service kernel's own, taken by the kernel itself
 * whenever it is the domain running.
 *
 * The virtual timer (PPI 27) is deliberately NOT a
 * pipe line.  It is the service kernel's own tick -
 * an arm64 kernel entered at EL1 ticks on the virtual
 * timer - so an expiry that lands in the service's
 * turn is the service's own clock event, and on the
 * shared register set it is indistinguishable from a
 * slice expiry: a hook that completed it would steal
 * the service's clock and freeze its time.  Each
 * domain's virtual-timer state is context-swapped
 * like everything else in the page, so during the
 * flat domain's own turns the virtual timer is the
 * flat domain's: its one-shot slice wake, armed
 * before every wait and rearmed by its wake handler
 * before handing over.
 *
 * Priorities are the hand-over's shielding: while the
 * flat domain runs, the CPU interface mask passes only
 * the flat domain's lines, so the service's lines pend
 * in the distributor - delayed, never lost, and taken
 * by the kernel the moment it resumes.  The slice
 * runs in both directions, on two different lines:
 * the flat domain loses the processor on schedule to
 * its virtual-timer wake (above), and the service
 * loses it to the flat domain's physical timer - a
 * line the service never programs, whose expiries in
 * the service's turns the hook consumes as hand-overs
 * (the flat side's counter, from which its deadlines
 * are computed, never stops, so nothing it waits for
 * is lost, only delivered as the hand-over itself).
 * A domain that never yields still loses the CPU on
 * schedule, in both directions.
 */
#ifndef TINYCSVC_PIPE_H
#define TINYCSVC_PIPE_H

/* the pipe page's offset inside the ledger region and
 * its size: one page, clear of the ledger struct */
#define TINYCPIPE_PAGE_OFF    0x8000ul
#define TINYCPIPE_PAGE_SIZE   0x1000ul

#define TINYCPIPE_MAGIC       0x31504954u /* "TIP1" */
#define TINYCPIPE_VERSION     1u

/* pipe states (pipe_page.state) */
#define TINYCPIPE_ST_IDLE     0u /* placed by the stub; the
    service kernel has not armed the pipe yet */
#define TINYCPIPE_ST_LIVE     1u /* armed: hand-overs run */

/* context slots */
#define TINYCPIPE_CTX_FLAT    0u
#define TINYCPIPE_CTX_KERN    1u

/* the flat domain's slice: the virtual timer is rearmed
 * this far out by whichever side consumes its line */
#define TINYCPIPE_SLICE_MS    25u

#ifndef __ASSEMBLER__
#ifndef __KERNEL__
#include <stdint.h>
#endif

/* one domain's full processor context.  The layout is
 * read and written by the shared switch core
 * (tinycpipe-core.s); the offsets are part of the
 * contract and are asserted where the core is built.
 * The GIC CPU-interface words are NOT here: each side
 * keeps its own in its own context handling around the
 * switch (the interface registers are memory-mapped at
 * addresses only the running side can know), in the
 * gicc_* fields of the pipe page's per-domain area
 * below. */
struct tinycpipe_ctx {
    uint64_t x[32];        /* x0..x30; slot 31 pads the
                              block to a 16-byte boundary
                              for the FP pairs below */
    uint64_t q[32][2];     /* q0..q31 */
    uint64_t sp_el1;
    uint64_t sp_el0;
    uint64_t elr_el1;      /* resume address */
    uint64_t spsr_el1;     /* resume state */
    uint64_t sctlr_el1;
    uint64_t tcr_el1;
    uint64_t ttbr0_el1;
    uint64_t ttbr1_el1;
    uint64_t mair_el1;
    uint64_t vbar_el1;
    uint64_t tpidr_el1;
    uint64_t tpidr_el0;
    uint64_t cntv_ctl_el0;
    uint64_t cntv_cval_el0;
    uint64_t fpcr;
    uint64_t fpsr;
    uint64_t reserved[8];
};

/* the pipe page: one page at TINYCPIPE_PAGE_OFF in the
 * ledger region. */
struct tinycpipe_page {
    uint32_t magic;
    uint32_t version;
    volatile uint32_t state;      /* TINYCPIPE_ST_* */
    volatile uint32_t kern_valid; /* the service context
        slot holds a resumable context */
    volatile uint32_t flat_valid; /* the flat context slot
        holds a resumable context */
    uint32_t reserved0;
    uint64_t generation;          /* bumped by the stub at
        placement; a service kernel that finds its saved
        generation changed knows the machine was
        repartitioned under it */
    /* hand-over evidence: each side counts what it did,
     * in the open, for either side (and the acceptance
     * harness, through the flat side) to read */
    volatile uint64_t stat_hook_taken;   /* pipe lines the
        service hook consumed */
    volatile uint64_t stat_to_flat;      /* hand-overs
        service -> flat */
    volatile uint64_t stat_to_kern;      /* hand-overs
        flat -> service */
    volatile uint64_t stat_flat_ticks;   /* slice wakes
        the flat side took itself */
    /* per-domain GIC CPU-interface state, saved and
     * restored by each side's own code around a switch:
     * [0] = flat, [1] = service */
    uint32_t gicc_ctlr[2];
    uint32_t gicc_pmr[2];
    uint32_t gicc_bpr[2];
    uint32_t gicc_abpr[2];
    uint32_t reserved1[8];
    /* the service kernel's transition TTBR0: a minimal
     * page table the kernel publishes at arm time that
     * maps this page at its physical address.  The
     * switch's tail runs at the page's physical address
     * under both regimes - the flat side's identity map
     * gives it for free; the kernel side reaches the
     * tail through this table, and restores its own
     * saved TTBR0 itself once it is back on its own
     * stacks. */
    uint64_t kern_trans_ttbr;
    struct tinycpipe_ctx ctx[2];
    /* the flat side's GIC distributor interrupt-enable
     * words (ISENABLER0..3), snapshotted by the entry
     * stub before the first switch.  The distributor is
     * the one GIC block both domains share, and the
     * service kernel's own distributor initialisation
     * disables every line it does not own - including
     * the lines the flat side's still-resident firmware
     * needs after the first hand-over to finish the
     * calls it is in the middle of (its boot volume's
     * completion line above all: with the line disabled
     * the firmware waits for a completion that can
     * never be signalled).  The enable registers are
     * write-one-to-enable, so the kernel module writing
     * these words back at arm time only ever adds the
     * flat side's lines back; the kernel's own enables
     * are never cleared by it. */
    uint32_t gicd_enable[4];
    /* the switch tail code lives in this page at
     * TINYCPIPE_TAIL_OFF, placed there by the entry
     * stub: position-independent instructions that run
     * at the page's physical address under either
     * domain's regime while the regime registers are
     * being exchanged. */
};

/* offset of the switch tail inside the pipe page */
#define TINYCPIPE_TAIL_OFF    0xC00ul

#ifndef __KERNEL__
/* The domain switch core, shared verbatim by both
 * sides (the service kernel carries the same source as
 * an in-tree object; the build keeps the two copies
 * identical).  Called as an ordinary function; it saves
 * the calling domain's full context into its slot of
 * the pipe page and resumes the other domain's context,
 * returning - in the other domain, at its own saved
 * call site - when that domain switches back.
 *
 *   page        - the pipe page, at the CALLING
 *                 domain's own address for it
 *   self        - the calling domain's slot
 *                 (TINYCPIPE_CTX_FLAT / TINYCPIPE_CTX_KERN)
 *   trans_ttbr0 - for the service domain only: the
 *                 transition TTBR0 value to run the
 *                 switch tail under (the flat domain
 *                 passes 0: its own TTBR0 already maps
 *                 the tail at the page's address)
 *   page_pa     - the pipe page's physical address
 *
 * The caller owns the GIC CPU-interface words around
 * the call: save its own into the page's gicc_* fields
 * before, restore its own after the return.  Callers
 * call with interrupts masked, and are resumed with
 * the mask state they saved.
 */
void tinycpipe_switch(void *page, unsigned self,
                      uint64_t trans_ttbr0, uint64_t page_pa);
#endif /* !__KERNEL__ */
#endif /* !__ASSEMBLER__ */
#endif /* TINYCSVC_PIPE_H */
