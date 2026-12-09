/* riscv64-peer-stub.c - the peer seat's entry stub for
 * riscv64: the partitioner and the machine's M-mode
 * firmware in one resident image.
 *
 * The harness places this stub at the RAM base, the
 * partition plan (peerplan-riscv64.bin) and the service
 * image (service-riscv64-peer-none.img) at the fixed
 * staging addresses of tinycsvc-peer-riscv64-stub.h, and
 * the flat payload at the plan's payload address.  Every
 * hart enters the stub.  Hart 0 partitions the machine:
 * it validates the plan (the user's own input - a plan
 * that is present and wrong is reported in the plan's own
 * terms and stops the boot, exactly as the aarch64 seat's
 * stub reports it), places the service image's parts in
 * the service partition, zeroes the channel window and
 * the resource ledger, publishes the peer descriptor and
 * the boot handoff, releases the service boot hart into
 * S-mode, and enters the flat payload itself.
 *
 * The stub then stays resident as the service kernel's
 * SBI - the standard supervisor binary interface, no
 * more: base, timer, IPI, remote fence, hart state
 * management, system reset.  The service kernel's CPUs
 * are started, stopped and restarted through it (its own
 * hotplug and kexec included); the flat side's worker
 * hart is released and reclaimed through the mailbox of
 * tinycsvc-peer-riscv64-stub.h.  There is no hypervisor
 * anywhere in this: the stub runs in M-mode, the two
 * operating systems run beside each other, and after the
 * partition neither is the other's loader.
 *
 * The partition's interrupt initial state, riscv form:
 * the PLIC belongs to the service side whole (every
 * device on this machine is a service device except the
 * UART, which interrupts nobody), so the stub programmes
 * no PLIC line at all; the doorbells are CLINT software
 * interrupts, per-hart registers with one writer per
 * direction, established by the act of partitioning
 * itself.  The stub's PMP closes its own span to S-mode
 * on every hart that runs S-mode; M-mode is never fenced
 * by it, which is what lets a hart serve either side.
 */
#include <stdint.h>
#include <stddef.h>

#include "tinycplat.h"
#include "tinycsvc-peer.h"
#include "tinycsvc-peer-riscv64-stub.h"

/* ---------------------------------------------------------------- */
/* small freestanding basics                                        */
/* ---------------------------------------------------------------- */

void *memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    while (n--)
        *d++ = (unsigned char)c;
    return dst;
}

void *memcpy(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--)
        *d++ = *s++;
    return dst;
}

/* ---------------------------------------------------------------- */
/* the UART (the flat side's console; the stub speaks on it         */
/* only while it partitions, and afterwards only to report a        */
/* fatal trap on a service hart)                                    */
/* ---------------------------------------------------------------- */

#define UART_BASE 0x10000000ull

static void uart_putc(int ch)
{
    while (!(*(volatile uint8_t *)(UART_BASE + 5) & 0x20))
        ;
    *(volatile uint8_t *)UART_BASE = (uint8_t)ch;
}

static void uart_init(void)
{
    *(volatile uint8_t *)(UART_BASE + 1) = 0x00;
    *(volatile uint8_t *)(UART_BASE + 3) = 0x80;
    *(volatile uint8_t *)(UART_BASE + 0) = 0x01;
    *(volatile uint8_t *)(UART_BASE + 1) = 0x00;
    *(volatile uint8_t *)(UART_BASE + 3) = 0x03;
    *(volatile uint8_t *)(UART_BASE + 2) = 0xC7;
    *(volatile uint8_t *)(UART_BASE + 4) = 0x0B;
}

static void pstr(const char *s)
{
    while (*s) {
        if (*s == '\n')
            uart_putc('\r');
        uart_putc(*s++);
    }
}

static void phex(uint64_t v)
{
    char buf[19];
    int i = 18;
    buf[i] = 0;
    if (!v)
        buf[--i] = '0';
    while (v) {
        unsigned d = (unsigned)(v & 0xF);
        buf[--i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v >>= 4;
    }
    pstr("0x");
    pstr(buf + i);
}

static void pdec(uint64_t v)
{
    char buf[21];
    int i = 20;
    buf[i] = 0;
    if (!v)
        buf[--i] = '0';
    while (v) {
        buf[--i] = (char)('0' + (v % 10));
        v /= 10;
    }
    pstr(buf + i);
}

/* ---------------------------------------------------------------- */
/* machine registers                                                */
/* ---------------------------------------------------------------- */

#define CLINT_BASE 0x02000000ull

static volatile uint32_t *clint_msip(unsigned hart)
{
    return (volatile uint32_t *)(unsigned long)
        (CLINT_BASE + 4 * hart);
}

static volatile uint64_t *clint_mtimecmp(unsigned hart)
{
    return (volatile uint64_t *)(unsigned long)
        (CLINT_BASE + 0x4000 + 8 * hart);
}

#define CSR_SET(csr, bits) \
    __asm__ volatile("csrs " #csr ", %0" :: "r"(bits) : "memory")
#define CSR_CLEAR(csr, bits) \
    __asm__ volatile("csrc " #csr ", %0" :: "r"(bits) : "memory")
#define CSR_WRITE(csr, v) \
    __asm__ volatile("csrw " #csr ", %0" :: "r"(v) : "memory")
#define CSR_READ(csr, v) \
    __asm__ volatile("csrr %0, " #csr : "=r"(v) :: "memory")

#define MIP_SSIP (1ull << 1)
#define MIP_STIP (1ull << 5)
#define MIE_MSIE (1ull << 3)
#define MIE_MTIE (1ull << 7)

static void fence_all(void)
{
    __asm__ volatile("fence" ::: "memory");
}

/* ---------------------------------------------------------------- */
/* hart state (SBI HSM values: 0 started, 1 stopped,                */
/* 2 start-pending, 3 stop-pending) and the SBI work queues         */
/* ---------------------------------------------------------------- */

#define STUB_MAX_HARTS 8
#define SBI_HART_STARTED       0
#define SBI_HART_STOPPED       1
#define SBI_HART_START_PENDING 2
#define SBI_HART_STOP_PENDING  3

volatile uint8_t stub_hart_state[STUB_MAX_HARTS];
static unsigned stub_nharts = 4;

struct stub_work {
    volatile uint32_t ipi;       /* set: forward an SSIP */
    volatile uint32_t fence_op;  /* 0 none, 1 fence.i,
                                  * 2 sfence.vma,
                                  * 3 sfence.vma + asid */
    volatile uint64_t fa0;       /* sfence start / asid
                                  * slot for op 3's addr */
    volatile uint64_t fa1;       /* sfence size / asid */
    volatile uint32_t seq;       /* bumped by the poster */
    volatile uint32_t done;      /* caught up by the hart */
};

static struct stub_work stub_work_q[STUB_MAX_HARTS];
static volatile uint32_t stub_lock_word;

static void stub_lock(void)
{
    while (__atomic_exchange_n(&stub_lock_word, 1,
                               __ATOMIC_ACQUIRE))
        ;
}

static void stub_unlock(void)
{
    __atomic_store_n(&stub_lock_word, 0, __ATOMIC_RELEASE);
}

/* run whatever the hart's queue holds; called from the
 * MSI trap handler and from the fence wait below (a hart
 * waiting on other harts' fences services its own queue
 * meanwhile, which is what keeps two harts fencing at
 * each other from deadlocking) */
static void stub_work_process(unsigned hart)
{
    struct stub_work *w = &stub_work_q[hart];
    uint32_t seq = w->seq;

    if (seq == w->done)
        return;
    if (w->ipi) {
        w->ipi = 0;
        CSR_SET(mip, MIP_SSIP);
    }
    if (w->fence_op == 1) {
        __asm__ volatile("fence.i" ::: "memory");
    } else if (w->fence_op == 2 || w->fence_op == 3) {
        uint64_t start = w->fa0, size = w->fa1;
        if (w->fence_op == 3) {
            uint64_t asid = w->fa1;
            if (start == 0 && size == ~0ull)
                __asm__ volatile("sfence.vma zero, %0"
                                 :: "r"(asid) : "memory");
            else
                __asm__ volatile("sfence.vma %0, %1"
                                 :: "r"(start), "r"(asid)
                                 : "memory");
        } else if (start == 0 && size == ~0ull) {
            __asm__ volatile("sfence.vma" ::: "memory");
        } else {
            uint64_t a;
            unsigned n = 0;
            for (a = start; a < start + size && n < 256;
                 a += 4096, n++)
                __asm__ volatile("sfence.vma %0"
                                 :: "r"(a) : "memory");
            if (a < start + size)
                __asm__ volatile("sfence.vma" ::: "memory");
        }
        w->fence_op = 0;
    }
    fence_all();
    w->done = seq;
}

/* post one work item to every hart in an SBI hart mask;
 * for fences, wait until each target has consumed it.
 * Returns once every target has processed the item. */
static void stub_post(unsigned self, uint64_t mask,
                      unsigned base, uint32_t fence_op,
                      uint64_t fa0, uint64_t fa1, int wait)
{
    uint32_t seqs[STUB_MAX_HARTS];
    unsigned t;
    uint64_t bit;

    for (t = 0; t < STUB_MAX_HARTS; t++)
        seqs[t] = 0;
    stub_lock();
    for (bit = 0; bit < 64; bit++) {
        if (!(mask & (1ull << bit)))
            continue;
        t = base + (unsigned)bit;
        if (t >= stub_nharts)
            continue;
        if (fence_op) {
            stub_work_q[t].fence_op = fence_op;
            stub_work_q[t].fa0 = fa0;
            stub_work_q[t].fa1 = fa1;
        } else {
            stub_work_q[t].ipi = 1;
        }
        fence_all();
        seqs[t] = ++stub_work_q[t].seq;
        *clint_msip(t) = 1;
    }
    stub_unlock();
    if (!wait)
        return;
    for (t = 0; t < stub_nharts; t++) {
        if (!seqs[t])
            continue;
        while (stub_work_q[t].done < seqs[t])
            stub_work_process(self);
    }
}

/* ---------------------------------------------------------------- */
/* the trap frame (layout fixed by riscv64-peer-stub.S)             */
/* ---------------------------------------------------------------- */

struct stub_frame {
    uint64_t reg[31];           /* x1..x31 */
    uint64_t cause;
    uint64_t epc;
    uint64_t tval;
    uint64_t status;
};

#define FR_A0(f) ((f)->reg[9])
#define FR_A1(f) ((f)->reg[10])
#define FR_A2(f) ((f)->reg[11])
#define FR_A3(f) ((f)->reg[12])
#define FR_A4(f) ((f)->reg[13])
#define FR_A5(f) ((f)->reg[14])
#define FR_A6(f) ((f)->reg[15])
#define FR_A7(f) ((f)->reg[16])

extern void stub_enter_s(uint64_t entry, uint64_t hart,
                         uint64_t arg);
extern void stub_enter_m(uint64_t entry, uint64_t arg);
extern void stub_park_self(void);
extern void stub_park_reentry(void);
extern void stub_flat_launch(void *bootinfo, uint64_t payload,
                             uint64_t stack_top);
extern void stub_finish(uint64_t code);

void stub_park_loop(unsigned hart);

/* ---------------------------------------------------------------- */
/* fatal traps on a service hart: report and park                   */
/* ---------------------------------------------------------------- */

static void stub_fatal(struct stub_frame *f, unsigned hart,
                       const char *what)
{
    pstr("tinyc peer stub: ");
    pstr(what);
    pstr(" on hart ");
    pdec(hart);
    pstr(" at epc ");
    phex(f->epc);
    pstr(", tval ");
    phex(f->tval);
    pstr("; the hart is parked\n");
    stub_hart_state[hart] = SBI_HART_STOPPED;
    stub_park_self();
}

/* send a synchronous trap the delegation registers do
 * not cover back into the hart's S-mode, the way the
 * hardware would have delivered it had it been delegated
 * (the redirect every M-mode firmware owes its
 * supervisor for the non-delegated causes) */
static void stub_redirect(struct stub_frame *f)
{
    uint64_t sstatus, stvec;

    CSR_READ(sstatus, sstatus);
    CSR_READ(stvec, stvec);
    CSR_WRITE(sepc, f->epc);
    CSR_WRITE(scause, f->cause);
    CSR_WRITE(stval, f->tval);
    {
        uint64_t ns = sstatus & ~((1ull << 1) | (1ull << 5)
                                  | (1ull << 8));
        if (sstatus & (1ull << 1))
            ns |= 1ull << 5;            /* SPIE = old SIE */
        if (((f->status >> 11) & 3) == 1)
            ns |= 1ull << 8;            /* SPP = from S */
        CSR_WRITE(sstatus, ns);
    }
    /* the trap return now lands on the supervisor's own
     * vector with its trap registers filled */
    f->epc = stvec & ~3ull;
    {
        uint64_t ms;
        CSR_READ(mstatus, ms);
        ms = (ms & ~(3ull << 11)) | (1ull << 11)  /* MPP = S */
             | (1ull << 7);                        /* MPIE */
        CSR_WRITE(mstatus, ms);
    }
}

/* ---------------------------------------------------------------- */
/* SBI                                                              */
/* ---------------------------------------------------------------- */

#define SBI_SUCCESS             0
#define SBI_ERR_FAILURE         (-1)
#define SBI_ERR_NOT_SUPPORTED   (-2)
#define SBI_ERR_INVALID_PARAM   (-3)
#define SBI_ERR_ALREADY_AVAIL   (-7)

#define SBI_EID_BASE   0x10ull
#define SBI_EID_TIME   0x54494D45ull   /* "TIME" */
#define SBI_EID_IPI    0x735049ull     /* "sPI"  */
#define SBI_EID_RFENCE 0x52464E43ull   /* "RFNC" */
#define SBI_EID_HSM    0x48534Dull     /* "HSM"  */
#define SBI_EID_SRST   0x53525354ull   /* "SRST" */

#define FINISHER_BASE 0x100000ull

static int sbi_probe(uint64_t eid)
{
    switch (eid) {
    case SBI_EID_BASE:
    case SBI_EID_TIME:
    case SBI_EID_IPI:
    case SBI_EID_RFENCE:
    case SBI_EID_HSM:
    case SBI_EID_SRST:
        return 1;
    default:
        return 0;
    }
}

static void sbi_dispatch(struct stub_frame *f, unsigned hart)
{
    uint64_t eid = FR_A7(f), fid = FR_A6(f);
    long err = SBI_SUCCESS;
    uint64_t value = 0;

    if (eid == 0x00) {                  /* legacy set_timer */
        *clint_mtimecmp(hart) = FR_A0(f);
        CSR_CLEAR(mip, MIP_STIP);
        FR_A0(f) = 0;
        f->epc += 4;
        return;
    }
    if (eid == 0x01) {                  /* legacy putchar */
        uart_putc((int)(FR_A0(f) & 0xFF));
        FR_A0(f) = 0;
        f->epc += 4;
        return;
    }
    if (eid == 0x02) {                  /* legacy getchar */
        FR_A0(f) = (*(volatile uint8_t *)(UART_BASE + 5)
                    & 0x01)
                   ? *(volatile uint8_t *)UART_BASE
                   : (uint64_t)-1;
        f->epc += 4;
        return;
    }

    switch (eid) {
    case SBI_EID_BASE:
        switch (fid) {
        case 0: value = 0x02000000ull; break;  /* spec 2.0 */
        case 1: value = 0x54494E59ull; break;  /* impl id */
        case 2: value = 1; break;              /* impl ver */
        case 3: value = sbi_probe(FR_A0(f)) ? 1 : 0; break;
        default: value = 0; break;   /* vendor/arch/imp ids */
        }
        break;

    case SBI_EID_TIME:
        if (fid != 0) {
            err = SBI_ERR_NOT_SUPPORTED;
            break;
        }
        *clint_mtimecmp(hart) = FR_A0(f);
        CSR_CLEAR(mip, MIP_STIP);
        break;

    case SBI_EID_IPI:
        if (fid != 0) {
            err = SBI_ERR_NOT_SUPPORTED;
            break;
        }
        stub_post(hart, FR_A0(f), (unsigned)FR_A1(f),
                  0, 0, 0, 0);
        break;

    case SBI_EID_RFENCE:
        switch (fid) {
        case 0:
            stub_post(hart, FR_A0(f), (unsigned)FR_A1(f),
                      1, 0, 0, 1);
            break;
        case 1:
            stub_post(hart, FR_A0(f), (unsigned)FR_A1(f),
                      2, FR_A2(f), FR_A3(f), 1);
            break;
        case 2:
            stub_post(hart, FR_A0(f), (unsigned)FR_A1(f),
                      3, FR_A2(f), FR_A4(f), 1);
            break;
        default:
            err = SBI_ERR_NOT_SUPPORTED;
            break;
        }
        break;

    case SBI_EID_HSM:
        switch (fid) {
        case 0: {                       /* hart_start */
            unsigned t = (unsigned)FR_A0(f);
            volatile struct tinycsvc_peer_stub_slot *s;
            if (t >= stub_nharts || t == hart) {
                err = SBI_ERR_INVALID_PARAM;
                break;
            }
            if (stub_hart_state[t] == SBI_HART_STARTED
                || stub_hart_state[t]
                       == SBI_HART_START_PENDING) {
                err = SBI_ERR_ALREADY_AVAIL;
                break;
            }
            s = tinycsvc_peer_stub_slot(t);
            s->entry = FR_A1(f);
            s->arg = FR_A2(f);
            s->mode = PEER_STUB_MODE_S;
            fence_all();
            s->flag = 1;
            stub_hart_state[t] = SBI_HART_START_PENDING;
            *clint_msip(t) = 1;
            break;
        }
        case 1:                         /* hart_stop */
            stub_hart_state[hart] = SBI_HART_STOPPED;
            fence_all();
            stub_park_self();           /* never returns */
        case 2:                         /* hart_suspend */
            if (FR_A0(f) == 0) {
                /* the default retentive suspend: sleep
                 * until an interrupt arrives, resume
                 * where the call was made */
                __asm__ volatile("wfi" ::: "memory");
            } else {
                err = SBI_ERR_NOT_SUPPORTED;
            }
            break;
        case 3:                         /* hart_status */
            if (FR_A0(f) >= stub_nharts)
                err = SBI_ERR_INVALID_PARAM;
            else
                value = stub_hart_state[FR_A0(f)];
            break;
        default:
            err = SBI_ERR_NOT_SUPPORTED;
            break;
        }
        break;

    case SBI_EID_SRST:
        if (fid != 0) {
            err = SBI_ERR_NOT_SUPPORTED;
            break;
        }
        switch (FR_A0(f)) {
        case 0:
            *(volatile uint32_t *)(unsigned long)
                FINISHER_BASE = 0x5555;
            for (;;)
                __asm__ volatile("wfi");
        case 1:
        case 2:
            *(volatile uint32_t *)(unsigned long)
                FINISHER_BASE = 0x7777;
            for (;;)
                __asm__ volatile("wfi");
        default:
            err = SBI_ERR_INVALID_PARAM;
            break;
        }
        break;

    default:
        err = SBI_ERR_NOT_SUPPORTED;
        break;
    }

    FR_A0(f) = (uint64_t)err;
    FR_A1(f) = value;
    f->epc += 4;
}

/* ---------------------------------------------------------------- */
/* the trap dispatch (called from riscv64-peer-stub.S)              */
/* ---------------------------------------------------------------- */

void stub_trap_dispatch(struct stub_frame *f, uint64_t hartid)
{
    unsigned hart = (unsigned)hartid;
    uint64_t cause = f->cause;

    if (cause >> 63) {
        uint64_t code = cause & 0xFF;
        if (code == 3) {                /* machine software */
            *clint_msip(hart) = 0;
            stub_work_process(hart);
        } else if (code == 7) {         /* machine timer */
            CSR_SET(mip, MIP_STIP);
        }
        /* anything else is masked at the source and is
         * not this firmware's to service */
        return;
    }
    if (cause == 9) {                   /* ecall from S */
        sbi_dispatch(f, hart);
        return;
    }
    if (((f->status >> 11) & 3) == 3)
        stub_fatal(f, hart, "fatal trap in M-mode");
    /* a synchronous trap from S or U that the delegation
     * registers leave with this firmware goes back to the
     * supervisor as its own trap */
    stub_redirect(f);
}

/* ---------------------------------------------------------------- */
/* the park loop: a hart the stub is not using waits here           */
/* for its mailbox slot to fill                                     */
/* ---------------------------------------------------------------- */

void stub_park_loop(unsigned hart)
{
    volatile struct tinycsvc_peer_stub_slot *s =
        tinycsvc_peer_stub_slot(hart);

    CSR_WRITE(mie, MIE_MSIE | MIE_MTIE);
    CSR_SET(mstatus, (1ull << 3));      /* MIE */
    for (;;) {
        if (s->flag) {
            uint64_t entry = s->entry, arg = s->arg;
            uint32_t mode = s->mode;

            s->flag = 0;
            fence_all();
            if (mode == PEER_STUB_MODE_S) {
                stub_hart_state[hart] = SBI_HART_STARTED;
                stub_enter_s(entry, hart, arg);
            }
            if (mode == PEER_STUB_MODE_M) {
                stub_hart_state[hart] = SBI_HART_STARTED;
                stub_enter_m(entry, arg);
                /* the worker hands the hart back through
                 * the park address, not by returning; a
                 * return is still a hand-back */
                stub_hart_state[hart] = SBI_HART_STOPPED;
                CSR_SET(mstatus, (1ull << 3));
            }
        }
        __asm__ volatile("wfi" ::: "memory");
    }
}

/* ---------------------------------------------------------------- */
/* plan validation failures: the plan and the service image         */
/* are the user's own inputs, so the report says what was           */
/* expected, what was found, and how to fix it, in those            */
/* files' own terms, then stops - booting in some other shape       */
/* than the plan asks for would be deciding for the user            */
/* ---------------------------------------------------------------- */

static void plan_fail(void)
{
    stub_finish(13);
}

static void plan_bad_range(const char *na, uint64_t a,
                           uint64_t asz, const char *nb,
                           uint64_t b, uint64_t bsz)
{
    pstr("tinyc peer stub: peerplan-riscv64.bin: the ");
    pstr(na);
    pstr(" range ");
    phex(a);
    pstr("..");
    phex(a + asz);
    pstr(" overlaps the ");
    pstr(nb);
    pstr(" range ");
    phex(b);
    pstr("..");
    phex(b + bsz);
    pstr(".  Partition regions must not overlap: move one "
         "of the two in the plan's layout constants and "
         "rebuild the plan (build-peer-image-riscv64.sh "
         "writes peerplan-riscv64.bin).\n");
    plan_fail();
}

static void load_plan(struct tinycsvc_peer_plan *plan)
{
    const struct tinycsvc_peer_plan *src =
        (const struct tinycsvc_peer_plan *)
        (unsigned long)PEER_STUB_PLAN_PA;

    *plan = *src;
    if (plan->magic != TINYCSVC_PEER_PLAN_MAGIC) {
        pstr("tinyc peer stub: peerplan-riscv64.bin: "
             "expected plan magic ");
        phex(TINYCSVC_PEER_PLAN_MAGIC);
        pstr(", found ");
        phex(plan->magic);
        pstr(".  The file placed with the boot files is "
             "not a partition plan in the format this stub "
             "reads (or it is damaged, or no plan was "
             "placed at all).  Rebuild it with "
             "build-peer-image-riscv64.sh and place the "
             "fresh peerplan-riscv64.bin with the boot "
             "files.\n");
        plan_fail();
    }
    if (plan->version != TINYCSVC_PEER_PLAN_VERSION) {
        pstr("tinyc peer stub: peerplan-riscv64.bin: this "
             "stub reads plan format version ");
        phex(TINYCSVC_PEER_PLAN_VERSION);
        pstr(", but the file is version ");
        phex(plan->version);
        pstr(".  The plan and the stub come from "
             "different builds: rebuild both from the same "
             "tree (build-peer-image-riscv64.sh writes "
             "peerplan-riscv64.bin) and place them "
             "together.\n");
        plan_fail();
    }
    if (plan->svc_mem_base < plan->flat_mem_base
            + plan->flat_mem_size
        && plan->flat_mem_base < plan->svc_mem_base
            + plan->svc_mem_size)
        plan_bad_range("service partition",
                       plan->svc_mem_base, plan->svc_mem_size,
                       "flat partition",
                       plan->flat_mem_base, plan->flat_mem_size);
    if (plan->window_pa < plan->svc_mem_base
            + plan->svc_mem_size
        && plan->svc_mem_base < plan->window_pa + 0x200000)
        plan_bad_range("channel window", plan->window_pa,
                       0x200000, "service partition",
                       plan->svc_mem_base, plan->svc_mem_size);
    if (plan->window_pa < plan->flat_mem_base
            + plan->flat_mem_size
        && plan->flat_mem_base < plan->window_pa + 0x200000)
        plan_bad_range("channel window", plan->window_pa,
                       0x200000, "flat partition",
                       plan->flat_mem_base, plan->flat_mem_size);
    if (plan->ledger_pa < plan->window_pa + 0x200000
        && plan->window_pa < plan->ledger_pa
            + plan->ledger_size)
        plan_bad_range("resource ledger", plan->ledger_pa,
                       plan->ledger_size, "channel window",
                       plan->window_pa, 0x200000);
    if (plan->pool_pa < plan->svc_mem_base + plan->svc_mem_size
        && plan->svc_mem_base < plan->pool_pa + plan->pool_size)
        plan_bad_range("frame pool", plan->pool_pa,
                       plan->pool_size, "service partition",
                       plan->svc_mem_base, plan->svc_mem_size);
    if (plan->pool_pa < plan->flat_mem_base + plan->flat_mem_size
        && plan->flat_mem_base < plan->pool_pa + plan->pool_size)
        plan_bad_range("frame pool", plan->pool_pa,
                       plan->pool_size, "flat partition",
                       plan->flat_mem_base, plan->flat_mem_size);
    if (plan->flat_cpu_mask & plan->svc_cpu_mask) {
        pstr("tinyc peer stub: peerplan-riscv64.bin: CPU ");
        phex(plan->flat_cpu_mask & plan->svc_cpu_mask);
        pstr(" (bit mask of the shared CPUs) is given to "
             "both sides: flat_cpu_mask ");
        phex(plan->flat_cpu_mask);
        pstr(", svc_cpu_mask ");
        phex(plan->svc_cpu_mask);
        pstr(".  A CPU starts on exactly one side; it can "
             "migrate later, but the initial masks must be "
             "disjoint.  Fix the masks in the plan's "
             "layout constants and rebuild.\n");
        plan_fail();
    }
    if (plan->svc_kernel_pa < plan->svc_mem_base
        || plan->svc_kernel_pa >= plan->svc_mem_base
           + plan->svc_mem_size) {
        pstr("tinyc peer stub: peerplan-riscv64.bin: the "
             "service kernel address ");
        phex(plan->svc_kernel_pa);
        pstr(" lies outside the service partition ");
        phex(plan->svc_mem_base);
        pstr("..");
        phex(plan->svc_mem_base + plan->svc_mem_size);
        pstr(".  The kernel is loaded inside its own "
             "partition: move the kernel address or the "
             "partition in the plan's layout constants and "
             "rebuild.\n");
        plan_fail();
    }
    pstr("tinyc peer stub: peer plan found\n");
}

/* the service image header's layout (tinycvirt-svc.h),
 * read field by field like the handoff itself */
struct svc_image_hdr_local {
    uint32_t magic;
    uint32_t version;
    uint64_t kernel_off, kernel_size;
    uint64_t initrd_off, initrd_size;
    uint64_t dtb_off,    dtb_size;
};

/* ---------------------------------------------------------------- */
/* the partition itself (hart 0)                                    */
/* ---------------------------------------------------------------- */

static struct tinycplat_bootinfo stub_bi;
static struct tinycplat_boot_mem stub_memmap[8];
static volatile uint32_t stub_boot_go;

static void stub_partition(void)
{
    struct tinycsvc_peer_plan plan;
    const struct svc_image_hdr_local *h;
    const uint8_t *img = (const uint8_t *)
        (unsigned long)PEER_STUB_SVCIMG_PA;
    struct tinycplat_peer_desc *d;
    uint64_t i;
    unsigned hart;

    uart_init();
    pstr("tinyc peer stub (riscv64)\n");
    load_plan(&plan);
    h = (const struct svc_image_hdr_local *)img;

    if (h->magic != 0x49565354u || h->version != 1u) {
        pstr("tinyc peer stub: service-riscv64-peer-none."
             "img: expected a service image (magic ");
        phex(0x49565354u);
        pstr(", format version ");
        phex(1);
        pstr("), but the file placed with the boot files "
             "has magic ");
        phex(h->magic);
        pstr(" and version ");
        phex(h->version);
        pstr(".  It is not a service image built by "
             "build-peer-image-riscv64.sh, or it is "
             "damaged.  Rebuild the service image and "
             "place the fresh "
             "service-riscv64-peer-none.img with the boot "
             "files.\n");
        stub_finish(14);
    }
    if (plan.svc_kernel_mem_size < h->kernel_size) {
        pstr("tinyc peer stub: the partition plan allows "
             "the service kernel ");
        phex(plan.svc_kernel_mem_size);
        pstr(" bytes of memory, but the service image's "
             "kernel file alone is ");
        phex(h->kernel_size);
        pstr(" bytes.  The plan and the image come from "
             "different builds: rebuild both with "
             "build-peer-image-riscv64.sh from the same "
             "tree and place peerplan-riscv64.bin and "
             "service-riscv64-peer-none.img together.\n");
        stub_finish(14);
    }

    /* the hart count the plan's masks name */
    {
        uint32_t m = plan.flat_cpu_mask | plan.svc_cpu_mask;
        unsigned n = 0;
        while (m) {
            n++;
            m >>= 1;
        }
        if (n > 0 && n <= STUB_MAX_HARTS)
            stub_nharts = n;
    }

    /* place the service parts; the span past the kernel
     * file is its zero-initialised memory, zeroed here -
     * the loader's half of the kernel boot contract */
    memcpy((void *)(unsigned long)plan.svc_kernel_pa,
           img + h->kernel_off, h->kernel_size);
    if (plan.svc_kernel_mem_size > h->kernel_size)
        memset((void *)(unsigned long)
                   (plan.svc_kernel_pa + h->kernel_size),
               0, plan.svc_kernel_mem_size - h->kernel_size);
    memcpy((void *)(unsigned long)plan.svc_initrd_pa,
           img + h->initrd_off, h->initrd_size);
    memcpy((void *)(unsigned long)plan.svc_boot_data_pa,
           img + h->dtb_off, h->dtb_size);
    pstr("tinyc peer stub: peer parts placed\n");

    /* the shared regions start empty */
    memset((void *)(unsigned long)plan.window_pa, 0,
           0x200000);
    memset((void *)(unsigned long)plan.ledger_pa, 0,
           plan.ledger_size);

    d = (struct tinycplat_peer_desc *)
        (unsigned long)plan.desc_pa;
    memset(d, 0, sizeof(*d));
    d->magic = TINYCPLAT_PEER_DESC_MAGIC;
    d->version = TINYCPLAT_PEER_DESC_VERSION;
    d->window_pa = plan.window_pa;
    d->ledger_pa = plan.ledger_pa;
    d->ledger_size = plan.ledger_size;
    d->pool_pa = plan.pool_pa;
    d->pool_size = plan.pool_size;
    d->pool_block_size = plan.pool_block_size;
    d->bell_to_svc_irq = plan.bell_to_svc_irq;
    d->bell_to_flat_irq = plan.bell_to_flat_irq;
    d->rsrc_to_flat_irq = plan.rsrc_to_flat_irq;
    d->flat_cpu_mask = plan.flat_cpu_mask;
    d->svc_cpu_mask = plan.svc_cpu_mask;
    d->migratable_idx = plan.migratable_idx;
    d->svc_boot_cpu_id = plan.svc_boot_cpu_id;
    d->own_cpu_id = 0;
    d->svc_mem_base = plan.svc_mem_base;
    d->svc_mem_size = plan.svc_mem_size;
    d->flat_mem_base = plan.flat_mem_base;
    d->flat_mem_size = plan.flat_mem_size;
    pstr("tinyc peer stub: peer descriptor published\n");

    /* the handoff for the flat payload */
    memset(&stub_bi, 0, sizeof stub_bi);
    stub_bi.magic = TINYCPLAT_BOOTINFO_MAGIC;
    stub_bi.version = TINYCPLAT_BOOTINFO_VERSION;
    stub_bi.variant = TINYCPLAT_BOOT_KERNEL;
    stub_bi.flags = TINYCPLAT_BOOT_F_MEMMAP;
    stub_bi.memmap = (uint64_t)(unsigned long)stub_memmap;
    stub_bi.memmap_count = 7;
    stub_bi.image_base = plan.flat_payload_base;
    stub_bi.image_size = 0;
    stub_bi.svc_image_base = PEER_STUB_SVCIMG_PA;
    stub_bi.svc_image_size = h->dtb_off
        + ((h->dtb_size + 4095) & ~4095ull);
    stub_bi.peer_desc = plan.desc_pa;
    stub_bi.peer_desc_size = sizeof(*d);
    {
        struct tinycplat_boot_mem *mm = stub_memmap;
        mm[0].base = PEER_STUB_BASE;
        mm[0].length = PEER_STUB_SPAN;
        mm[0].type = TINYCPLAT_MEM_RESERVED;
        mm[1].base = plan.svc_mem_base + PEER_STUB_SPAN;
        mm[1].length = plan.svc_mem_size - PEER_STUB_SPAN;
        mm[1].type = TINYCPLAT_MEM_RESERVED;
        mm[2].base = plan.window_pa;
        mm[2].length = 0x200000;
        mm[2].type = TINYCPLAT_MEM_RESERVED;
        mm[3].base = plan.ledger_pa;
        mm[3].length = plan.ledger_size;
        mm[3].type = TINYCPLAT_MEM_RESERVED;
        mm[4].base = plan.pool_pa;
        mm[4].length = plan.pool_size;
        mm[4].type = TINYCPLAT_MEM_RESERVED;
        mm[5].base = PEER_STUB_SVCIMG_PA;
        mm[5].length = stub_bi.svc_image_size;
        mm[5].type = TINYCPLAT_MEM_RESERVED;
        mm[6].base = plan.flat_mem_base;
        mm[6].length = plan.flat_mem_size;
        mm[6].type = TINYCPLAT_MEM_USABLE;
    }

    /* every mailbox slot learns the park address, and
     * the service boot hart's first release is posted
     * before the other harts are let go */
    for (hart = 0; hart < STUB_MAX_HARTS; hart++) {
        volatile struct tinycsvc_peer_stub_slot *s =
            tinycsvc_peer_stub_slot(hart);
        s->entry = 0;
        s->arg = 0;
        s->mode = PEER_STUB_MODE_NONE;
        s->flag = 0;
        s->park_addr = (uint64_t)(unsigned long)
            stub_park_reentry;
    }
    for (hart = 0; hart < stub_nharts; hart++)
        stub_hart_state[hart] = SBI_HART_STOPPED;
    stub_hart_state[0] = SBI_HART_STARTED;
    {
        unsigned boot = (unsigned)plan.svc_boot_cpu_id;
        volatile struct tinycsvc_peer_stub_slot *s =
            tinycsvc_peer_stub_slot(boot);
        s->entry = plan.svc_kernel_pa;
        s->arg = plan.svc_boot_data_pa;
        s->mode = PEER_STUB_MODE_S;
        fence_all();
        s->flag = 1;
        stub_hart_state[boot] = SBI_HART_START_PENDING;
    }
    fence_all();
    __atomic_store_n(&stub_boot_go, 1, __ATOMIC_RELEASE);
    pstr("tinyc peer stub: peer service released, "
         "entering the flat payload\n");

    stub_flat_launch(&stub_bi, plan.flat_payload_base,
                     plan.flat_mem_base + plan.flat_mem_size);
    for (;;)
        __asm__ volatile("wfi");
    (void)i;
}

/* ---------------------------------------------------------------- */
/* per-hart entry (from _start in the assembly)                     */
/* ---------------------------------------------------------------- */

void stub_hart_entry(uint64_t hartid)
{
    unsigned hart = (unsigned)hartid;

    /* this hart's M-mode regime, the same on every hart:
     * the exceptions and interrupts the supervisor does
     * not take stay with this firmware, its counters are
     * readable, and the stub's own span is closed to
     * S-mode (PMP entry 0, never locked, so M-mode - the
     * flat side included - is never fenced by it) while
     * everything else is open (entry 1) */
    CSR_WRITE(medeleg, 0xB109ull);
    CSR_WRITE(mideleg, 0x222ull);
    CSR_WRITE(mcounteren, 0xFFFFFFFFull);
    /* menvcfg (0x30A): STCE on, everything else off.
     * The supervisor's timer driver uses the Sstc
     * stimecmp CSR directly once the device tree
     * declares the extension; with STCE clear that
     * access is an illegal instruction in S-mode
     * (measured on 6.6.58).  Firmware that hands the
     * hart to a supervisor enables it, as OpenSBI
     * does; the rest of menvcfg (Svpbmt, cache-block
     * enables) stays at its reset value. */
    __asm__ volatile("csrw 0x30A, %0" :: "r"(1ull << 63) : "memory");  /* menvcfg.STCE */
    CSR_WRITE(scounteren, 0xFFFFFFFFull);
    CSR_WRITE(pmpaddr0, 0x2003FFFFull);   /* NAPOT 2 MiB at 0x80000000, no S-mode RWX */
    CSR_WRITE(pmpaddr1, ~0ull);
    CSR_WRITE(pmpcfg0, 0x1F18ull);
    CSR_WRITE(mie, MIE_MSIE | MIE_MTIE);
    *clint_mtimecmp(hart) = ~0ull;

    if (hart == 0) {
        stub_partition();               /* never returns */
        for (;;)
            __asm__ volatile("wfi");
    }
    while (!__atomic_load_n(&stub_boot_go, __ATOMIC_ACQUIRE))
        ;
    stub_park_loop(hart);
    for (;;)
        __asm__ volatile("wfi");
}
