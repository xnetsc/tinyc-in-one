/* tinycsvc-peer.h - the co-resident (peer) seat of the
 * service component: the partition plan, the descriptor the
 * entry stub publishes, and the shared resource ledger.
 *
 * In this seat there is no guest and no hypervisor: the
 * entry stub partitions the machine at boot - an initial
 * division of CPUs, memory and devices, published, not
 * hard - and starts two operating systems side by side on
 * their own CPUs: the flat program and the service Linux,
 * as equals.  The service Linux owns the machine's service
 * devices whole; the flat program owns its own partition.
 * Neither is the other's hypervisor: the flat side has no
 * path that starts, stops or resets the service Linux, and
 * the service Linux's survival never depends on the flat
 * program.  It is the only seat there is: the service is
 * never run as the flat program's guest.
 *
 * The channel between them is the wire protocol of
 * tinycsvc-proto.h: the shared window sits in a memory
 * region the partition plan reserves for both sides, and
 * the doorbells are real interrupts - each side pends an
 * interrupt toward the other side's CPU through its own
 * interrupt controller.  The framework state machine and
 * the readiness gate are the service component's one set,
 * shared by every seat.
 *
 * The initial partition is a starting point, not a wall:
 * CPUs migrate between the sides whole (a CPU is offlined
 * by its owner, marked free in the ledger, and onlined by
 * its new owner), and memory is lent from a shared frame
 * pool the plan reserves, accounted in the ledger below -
 * the minimum each side keeps is the only part that does
 * not circulate.  The borrow protocol rides the same
 * shared-memory + doorbell transport as the channel; the
 * wire intent set does not grow.
 *
 * The service side of this header (the ledger layout, the
 * /dev/tinycsvc peer offsets) is consumed by components
 * that ship inside the service image - the channel module
 * and the resource worker - which the framework maintains;
 * no user code runs inside the service Linux.  The flat
 * side of this header is the resource surface a flat
 * program uses to lend, reclaim and observe.
 */
#ifndef TINYCSVC_PEER_H
#define TINYCSVC_PEER_H

/* ------------------------------------------------------------------ */
/* constants shared by every seat of the protocol (no types here,   */
/* so the kernel module can take this section too)                  */
/* ------------------------------------------------------------------ */

/* /dev/tinycsvc mmap offsets, in pages, beyond the channel
 * window (offset 0, tinycsvc-proto.h): the resource ledger,
 * then the frame-pool arena at one pool block per 512-page
 * slot - block i is mapped at ARENA + i * 512 pages. */
#define TINYCSVC_PEER_MMAP_LEDGER_PGOFF   512ul
#define TINYCSVC_PEER_MMAP_ARENA_PGOFF    1024ul
#define TINYCSVC_PEER_MMAP_BLOCK_PAGES    512ul

/* /dev/tinycsvc ioctl: pend the resource doorbell toward
 * the flat side (the service side's resource notifications
 * travel as a real interrupt, like the channel doorbell).
 * The argument is ignored. */
#define TINYCSVC_IOC_PEND_RSRC            0x54A1ul

/* ledger word values */
#define TINYCSVC_PEER_OWNER_FREE   0u
#define TINYCSVC_PEER_OWNER_FLAT   1u
#define TINYCSVC_PEER_OWNER_SVC    2u

#define TINYCSVC_PEER_CPU_CMD_NONE        0u
#define TINYCSVC_PEER_CPU_CMD_ONLINE_SVC  1u /* flat asks the
    service to online the CPU for itself */
#define TINYCSVC_PEER_CPU_CMD_OFFLINE     2u /* flat asks the
    service to offline the CPU and free it */

#define TINYCSVC_PEER_MEM_CMD_NONE     0u
#define TINYCSVC_PEER_MEM_CMD_CLAIM    1u /* flat asks the
    service worker to claim blocks as its arena */
#define TINYCSVC_PEER_MEM_CMD_RELEASE  2u /* and to give
    them back */

#define TINYCSVC_PEER_CTL_REBOOT_REQ   0x1u /* the flat side
    asks the service Linux to restart itself (its own
    kexec); the service worker acknowledges in svc_state */
#define TINYCSVC_PEER_SVC_DOWN         0u
#define TINYCSVC_PEER_SVC_ALIVE        1u
#define TINYCSVC_PEER_SVC_REBOOTING    2u

/* the two-stage boot's decision words (the ledger's snap
 * section below): the service's first stage publishes the
 * snapshot information and waits; the flat side answers
 * with a decision.  The sequence words pair them: a
 * decision counts only for the wait whose sequence it
 * carries. */
#define TINYCSVC_SNAP_ST_NONE     0u /* no first stage is
    waiting (the full kernel booted, or none runs) */
#define TINYCSVC_SNAP_ST_WAITING  1u /* the first stage is up,
    the information is published, a decision is awaited */
#define TINYCSVC_SNAP_DEC_NONE     0u
#define TINYCSVC_SNAP_DEC_CONTINUE 1u /* boot the full service
    kernel and start normally */
#define TINYCSVC_SNAP_DEC_RESTORE  2u /* restore the recorded
    snapshot instead of booting */

/* named negative results of the flat resource surface */
#define TINYCSVC_PEER_E_NOPEER   (-300) /* no peer descriptor
    in the boot handoff: this program runs alone */
#define TINYCSVC_PEER_E_STATE    (-301) /* the resource is not
    in the state the operation needs */
#define TINYCSVC_PEER_E_TIMEOUT  (-302) /* the other side did
    not complete the handover in time */
#define TINYCSVC_PEER_E_NOMEM    (-303) /* the frame pool has
    fewer free blocks than asked */

#ifndef __KERNEL__
#include <stdint.h>
#include "tinycsvc-proto.h" /* struct tinycsvc_snap_info,
    embedded in the ledger below */

/* ------------------------------------------------------------------ */
/* the partition plan file (peerplan.bin): the deployment's         */
/* partition map, read by the entry stub when it sits beside the    */
/* payload.  Data, not code: the stub carries no partition of its   */
/* own, and a boot volume without this file boots the payload       */
/* alone, exactly as before.                                        */
/* ------------------------------------------------------------------ */

#define TINYCSVC_PEER_PLAN_MAGIC   0x31505054u /* "TPP1" */
#define TINYCSVC_PEER_PLAN_VERSION 2u

/* plan flags (the plan's flags word) */
#define TINYCSVC_PEER_PLAN_F_PEER1 0x1u /* the single-CPU
    co-kernel seat (tinycsvc-pipe.h): the two sides share
    the boot CPU through the interrupt pipe instead of
    starting on CPUs of their own; the stub enters the
    service kernel through the pipe's switch core and
    never issues a PSCI CPU_ON for it */

struct tinycsvc_peer_plan {
    uint32_t magic;
    uint32_t version;
    uint64_t flat_payload_base; /* where the stub places the
                                 * flat payload */
    uint64_t svc_kernel_pa;     /* the service kernel Image */
    uint64_t svc_initrd_pa;     /* the service initramfs */
    uint64_t svc_boot_data_pa;  /* the boot data block the
                                 * service kernel's entry
                                 * protocol takes (aarch64 and
                                 * riscv64: the device tree;
                                 * x86_64: its setup block) */
    uint64_t desc_pa;           /* where the stub writes the
                                 * peer descriptor (flat side) */
    uint64_t window_pa;         /* the channel window */
    uint64_t ledger_pa;         /* the resource ledger */
    uint64_t ledger_size;
    uint64_t pool_pa;           /* the shared frame pool */
    uint64_t pool_size;
    uint64_t pool_block_size;
    uint64_t svc_boot_cpu_id;   /* the CPU the stub starts
                                 * the service on, in the
                                 * architecture's native CPU
                                 * identifier (aarch64: MPIDR,
                                 * x86_64: APIC id, riscv64:
                                 * hart id) */
    uint32_t flat_cpu_mask;     /* logical CPU indices the
                                 * flat side starts with */
    uint32_t svc_cpu_mask;      /* logical CPU indices the
                                 * service starts with */
    uint32_t migratable_idx;    /* the CPU index that
                                 * migrates in the acceptance
                                 * flow */
    uint32_t bell_to_svc_irq;   /* doorbell interrupt numbers,
                                 * in the receiving side's
                                 * interrupt-controller
                                 * numbering (aarch64: GIC
                                 * INTID) */
    uint32_t bell_to_flat_irq;
    uint32_t rsrc_to_flat_irq;
    uint32_t flags;             /* TINYCSVC_PEER_PLAN_F_* */
    uint64_t svc_mem_base, svc_mem_size;   /* the service
                                 * partition (its minimum) */
    uint64_t flat_mem_base, flat_mem_size; /* the flat
                                 * partition (its minimum) */
    uint64_t svc_kernel_mem_size; /* the service kernel's
                                 * full runtime footprint (file
                                 * image plus its zero-initialised
                                 * span): the stub reserves this
                                 * much at svc_kernel_pa and
                                 * zeroes everything past the
                                 * file bytes - the loader's half
                                 * of the kernel boot contract */
};

/* ------------------------------------------------------------------ */
/* the peer descriptor: filled in by the entry stub, published      */
/* through the boot handoff's peer_desc field (tinycplat.h).  The   */
/* flat side's view of the partition it booted into.                */
/* ------------------------------------------------------------------ */

#define TINYCPLAT_PEER_DESC_MAGIC   0x31445054u /* "TPD1" */
#define TINYCPLAT_PEER_DESC_VERSION 1u

struct tinycplat_peer_desc {
    uint32_t magic;
    uint32_t version;
    uint64_t window_pa;
    uint64_t ledger_pa;
    uint64_t ledger_size;
    uint64_t pool_pa;
    uint64_t pool_size;
    uint64_t pool_block_size;
    uint32_t bell_to_svc_irq;
    uint32_t bell_to_flat_irq;
    uint32_t rsrc_to_flat_irq;
    uint32_t flat_cpu_mask;
    uint32_t svc_cpu_mask;
    uint32_t migratable_idx;
    uint64_t svc_boot_cpu_id;
    uint64_t own_cpu_id;        /* the flat boot CPU, in the
                                 * architecture's native CPU
                                 * identifier */
    uint64_t svc_mem_base, svc_mem_size;
    uint64_t flat_mem_base, flat_mem_size;
};

/* ------------------------------------------------------------------ */
/* the resource ledger: one page of shared memory both sides map    */
/* writable.  Every multi-word handover is sequenced with the       */
/* sequence words; single-word claims are made under the lock       */
/* word with the architecture's exclusive atomics, the same on      */
/* both sides.  The ledger is bookkeeping, not a channel: the       */
/* channel window is where operations travel.                       */
/* ------------------------------------------------------------------ */

/* resource-request operations and verdicts */
#define TINYCSVC_RSRC_SLOTS   4
#define TINYCSVC_RSRC_TEXT    480
#define TINYCSVC_RSRC_OP_CONSOLE_WRITE 1u
#define TINYCSVC_RSRC_ST_PENDING       0
#define TINYCSVC_RSRC_OK               1
#define TINYCSVC_RSRC_E_REJECTED       (-400)
#define TINYCSVC_RSRC_E_OP             (-401)

#define TINYCSVC_LEDGER_MAGIC   0x31474C54u /* "TLG1" */
#define TINYCSVC_LEDGER_VERSION 1u
#define TINYCSVC_LEDGER_MAX_CPUS   8
#define TINYCSVC_LEDGER_MAX_BLOCKS 64

struct tinycsvc_ledger {
    uint32_t magic;
    uint32_t version;
    volatile uint32_t lock;         /* 0 = free */
    uint32_t reserved0;
    volatile uint64_t svc_heartbeat;  /* the service worker's
                                       * beat; stops when the
                                       * service Linux is down */
    volatile uint64_t flat_heartbeat;
    volatile uint32_t svc_state;      /* TINYCSVC_PEER_SVC_* */
    volatile uint32_t control;        /* TINYCSVC_PEER_CTL_* */
    /* per-CPU ownership and the migration handshake */
    volatile uint32_t cpu_owner[TINYCSVC_LEDGER_MAX_CPUS];
    volatile uint32_t cpu_cmd[TINYCSVC_LEDGER_MAX_CPUS];
    volatile uint32_t cpu_cmd_seq[TINYCSVC_LEDGER_MAX_CPUS];
    volatile uint32_t cpu_ack_seq[TINYCSVC_LEDGER_MAX_CPUS];
    volatile uint32_t cpu_started[TINYCSVC_LEDGER_MAX_CPUS];
        /* set by whichever side currently runs the CPU's
         * worker loop, once it is counting */
    volatile uint64_t svc_work[TINYCSVC_LEDGER_MAX_CPUS];
    volatile uint64_t flat_work[TINYCSVC_LEDGER_MAX_CPUS];
    /* the frame pool: one owner byte per block */
    volatile uint8_t pool_owner[TINYCSVC_LEDGER_MAX_BLOCKS];
    volatile uint32_t pool_held_flat;
    volatile uint32_t pool_held_svc;
    /* the service-arena handshake (the flat side asks, the
     * service worker claims blocks as its own arena) */
    volatile uint32_t mem_cmd;
    volatile uint32_t mem_cmd_blocks;
    volatile uint32_t mem_cmd_seq;
    volatile uint32_t mem_ack_seq;
    volatile int32_t  mem_result;
    volatile uint64_t svc_arena_bytes;
    volatile uint32_t svc_arena_first;
    uint32_t reserved1;
    /* the resource-request queue: ownership is not a wall.
     * When the service side wants an operation on a
     * resource the flat side owns outright (first of all:
     * writing to the operator console), it does not touch
     * the resource and it is not silently dropped either:
     * it queues a request here and rings the resource
     * bell; the flat side dispatches it in normal flow to
     * the registered callback - or to the framework's
     * default handler, which forwards the request to the
     * owning device unchanged - and the verdict travels
     * back in the slot's status word, so the service side
     * always gets a definite answer. */
    volatile uint32_t rsrc_head;    /* service producer */
    volatile uint32_t rsrc_tail;    /* flat consumer */
    volatile uint32_t rsrc_phase;   /* flat-owned phase word
                                     * (acceptance sequencing) */
    volatile uint32_t rsrc_defaulted; /* requests the default
                                     * handler forwarded */
    volatile uint32_t rsrc_handled;   /* requests completed */
    volatile uint32_t rsrc_svc_state; /* the service worker's
                                     * sender progress */
    volatile int32_t  rsrc_svc_last_status;
    struct tinycsvc_rsrc_slot {
        volatile uint32_t seq;
        volatile uint32_t op;       /* TINYCSVC_RSRC_OP_* */
        volatile int32_t  status;   /* TINYCSVC_RSRC_ST_* while
                                     * queued; the verdict
                                     * (TINYCSVC_RSRC_OK or a
                                     * named negative) once
                                     * completed */
        volatile uint32_t len;
        char text[TINYCSVC_RSRC_TEXT];
            /* payload in its original location; whether
             * to copy it out is the callback's decision */
    } rsrcq[TINYCSVC_RSRC_SLOTS];
    /* the two-stage boot's snapshot decision section.  The
     * first stage (its own tiny kernel, before the full
     * service kernel exists) publishes the snapshot
     * information it read from the reserved area's header
     * and waits here; the flat side's client answers through
     * snap_decision/snap_decision_seq.  A refused restore
     * lands in snap_result (a TINYCSVC_SNAP_E_*) and the
     * wait stays open - the flat side is consulted again
     * and may choose the full boot instead.  snap_result is
     * also where a handover failure lands.  The section is
     * carried by the ledger's existing lock. */
    volatile uint32_t snap_state;        /* TINYCSVC_SNAP_ST_* */
    volatile uint32_t snap_boot_seq;     /* this first-stage
        boot's sequence; bumped by the first stage for every
        wait it opens */
    volatile uint32_t snap_decision;     /* TINYCSVC_SNAP_DEC_* */
    volatile uint32_t snap_decision_seq; /* the snap_boot_seq
        the decision answers */
    volatile int32_t  snap_result;       /* 0, or a
        TINYCSVC_SNAP_E_* refusing the chosen restore */
    struct tinycsvc_snap_info snap_info; /* as published by
        the first stage; the flat side copies snap_result
        into its last_result before consulting */
};

/* (the TINYCSVC_RSRC_* constants are defined above the
 * ledger struct, which embeds the queue) */

/* ------------------------------------------------------------------ */
/* the flat side's resource surface (tinycsvc-peer-*.c)             */
/* ------------------------------------------------------------------ */

/* The descriptor the stub published, or NULL when this
 * program booted alone. */
const struct tinycplat_peer_desc *tinycsvc_peer_desc(void);

/* The shared ledger, mapped at its physical address (each
 * architecture's flat-side implementation maps the shared
 * regions at their physical addresses), or NULL without a
 * peer. */
volatile struct tinycsvc_ledger *tinycsvc_peer_ledger(void);

/* The two-stage boot's decision section, under the ledger
 * lock: read the first stage's published wait (its state,
 * its boot sequence, the result word, and the snapshot
 * information block), and give the decision for a wait's
 * sequence (TINYCSVC_SNAP_DEC_*).  snap_read returns 0, or
 * -1 without a peer.  The first stage polls the ledger, so
 * giving a decision needs no doorbell. */
int  tinycsvc_peer_snap_read(uint32_t *state_out,
                             uint32_t *seq_out,
                             int32_t *result_out,
                             struct tinycsvc_snap_info *info_out);
void tinycsvc_peer_snap_decide(uint32_t seq, uint32_t decision);

/* CPU migration.  Each call drives one handover to
 * completion (waiting on the ledger, with a generous bound)
 * and returns 0, or a named negative above.  The CPU index
 * is the logical index the plan's CPU masks name; each
 * architecture's implementation maps it to its native CPU
 * identifier. */
int tinycsvc_peer_cpu_svc_online(unsigned idx);
int tinycsvc_peer_cpu_svc_offline(unsigned idx);
int tinycsvc_peer_cpu_flat_start(unsigned idx);
int tinycsvc_peer_cpu_flat_stop(unsigned idx);
/* The work counters either side's worker loop on that CPU
 * has published; svc_side != 0 reads the service's. */
uint64_t tinycsvc_peer_cpu_work(unsigned idx, int svc_side);

/* Frame-pool claims by the flat side itself: fills up to n
 * block indices, returns 0 or TINYCSVC_PEER_E_NOMEM (in
 * which case nothing was claimed).  A claimed block's
 * address is pool_pa + idx * pool_block_size, the
 * descriptor's fields. */
int tinycsvc_peer_mem_claim(unsigned n, unsigned *blocks_out);
int tinycsvc_peer_mem_release(const unsigned *blocks,
                              unsigned n);
/* Ask the service worker to claim n blocks as its arena
 * (and to release them): the blocks stay the service's
 * until released; svc_arena_bytes in the ledger reports
 * what it holds. */
int tinycsvc_peer_mem_svc_claim(unsigned n);
int tinycsvc_peer_mem_svc_release(void);

/* Ask the service Linux to restart itself.  The flat side
 * only ever observes the restart - through this ledger's
 * state word and through the channel's session change; it
 * has no hand in performing it. */
int tinycsvc_peer_request_reboot(void);
uint64_t tinycsvc_peer_svc_heartbeat(void);

/* Resource requests from the service side (see the
 * ledger's rsrcq).  A request arrives as this struct: the
 * operation, and the payload in its original location in
 * the ledger - copying it out, or not, is the callback's
 * own decision.  The callback's return value is the
 * verdict the service side receives: 0 (reported as
 * TINYCSVC_RSRC_OK) or a named negative such as
 * TINYCSVC_RSRC_E_REJECTED.  The framework makes no
 * decision of its own: with no callback registered, the
 * default handler runs, and the default handler is
 * exactly tinycsvc_peer_rsrc_forward() - a registered
 * callback may inspect or rewrite the request and then
 * call the forward itself, or refuse it. */
struct tinycsvc_rsrc_req {
    uint32_t op;
    uint32_t len;
    uint32_t seq;
    const char *text;   /* the payload, in place; valid
                         * only during the callback */
};
typedef int (*tinycsvc_rsrc_handler)(struct tinycsvc_rsrc_req *req);
void tinycsvc_peer_on_resource(tinycsvc_rsrc_handler h);
int  tinycsvc_peer_rsrc_forward(struct tinycsvc_rsrc_req *req);
/* Drain the request queue, dispatching in normal flow
 * (never in interrupt context - the bell only counts).
 * Called by the peer machine's pump; a program may also
 * call it from its own flow.  Returns how many requests
 * were completed. */
int  tinycsvc_peer_rsrc_dispatch(void);

#endif /* !__KERNEL__ */
#endif /* TINYCSVC_PEER_H */
