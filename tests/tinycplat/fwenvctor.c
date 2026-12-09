/* fwenvctor - the round-178 construction rig's resident
 * piece: the code that sits in the chain's first seat on
 * an unlocked device and builds the CCA firmware
 * environment through the library face in
 * tinycplat-fwenv.h.
 *
 * What the rig does around the one library call:
 *
 *   - It owns EL3 until the constructed TF-A takes over.
 *   - In fetch mode the service Linux runs in its own
 *     machine (run_fwenv.sh runs two QEMU instances) and

 *     the two sides share one ivshmem memory window.
 *   - In single-machine fetch mode (run_fwenv_single.sh)
 *     the service Linux runs on the second CPU of this
 *     same machine, released through the pen below, and
 *     the window is a reserved DRAM range.  The
 *     constructor assigns the window's BAR itself through
 *     PCI config space, posts the channel magic, then
 *     asks the server, component by component, for the
 *     firmware bytes - the service Linux owns the files;
 *     this side owns no filesystem.  The library's fetch
 *     callback below is that channel's client half.  When
 *     the last component is delivered the server raises
 *     the window's done flag and powers its own machine
 *     off; the callback waits for the flag before the
 *     library enters TF-A.
 *   - In memory mode the same library call runs with the
 *     components already staged in DRAM by the loader.
 *
 * The construction itself is one call:

 * tinycplat_fwenv_build(), with an options struct
 * whose zero value is valid.  Before it, this file probes
 * the face's parameter discipline: an options struct with
 * a field set for the source that was not selected must
 * be refused by name (FWENV-DISC-OK).  Everything else in
 * this file is rig plumbing the caller of the library
 * never sees.

 */

#include <stdint.h>
#include <stddef.h>

#include "tinycplat.h"
#include "tinycplat-fwenv.h"

void *memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    while (n--) *d++ = (unsigned char)c;
    return dst;
}

void *memcpy(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--) *d++ = *s++;
    return dst;
}

/* ---------------- rig layout ---------------- */

#define CFG_ADDR    0x41A0F000ul   /* loader-placed config */
#define PEN_ADDR    0x41A10000ul   /* pen + EL3 state */
#define CHAN_ADDR   0x8002000000ul /* service channel window:
                                    * the shared-memory BAR of
                                    * an ivshmem device, assigned
                                    * by pci_setup_chan() below */

#define CHAN_LOCAL_ADDR 0x7E000000ul /* single-machine shape:
                                    * the channel window is a
                                    * reserved DRAM range in
                                    * this same machine, above
                                    * the memory the service
                                    * kernel's DTB describes,
                                    * so its /dev/mem mapping
                                    * is device memory to it */

#define LINUX_DTB   0x47000000ul
#define LINUX_ENTRY 0x48000000ul
#define STAGE_TFA   0x70000000ul
#define STAGE_RMM   0x71000000ul
#define STAGE_PAY   0x72000000ul

struct cfg {
    uint64_t mode;                 /* 0 = fetch, 1 = memory */
    uint64_t sz[3];                /* memory mode: sizes */
};

struct pen {
    volatile uint64_t rel_flag;    /* release id (aff + 1) */
    volatile uint64_t rel_entry;
    volatile uint64_t rel_arg0;
    volatile uint64_t svc_done;    /* service CPU parked */
    volatile uint64_t parked;
};

struct chan_hdr {
    volatile uint64_t magic;
    volatile uint64_t req_seq;
    volatile uint64_t resp_seq;
    volatile uint64_t op;          /* 1 STAT, 2 READ, 3 DONE */
    volatile uint64_t comp;
    volatile uint64_t offset;
    volatile uint64_t want;
    volatile uint64_t result;
    volatile uint64_t resp_len;
    volatile uint64_t svc_ready;
    volatile uint64_t done_flag;
};

#define CHAN_MAGIC 0x4657454Eul    /* "FWEN" */



#define CHAN_CHUNK 0x8000u

extern void ctor_set_vbar(void);
extern void ctor_sev(void);
extern void fwenv_pen_tail(void);
extern void ctor_dump_regs(uint64_t *out);

static void hang(void)
{
    for (;;) tinycplat_cpu_halt();
}


static void fail_fw(int rc, const struct tinycplat_fwenv_info *info)

{
    tinycplat_puts("FWENV-FAIL rc=");
    tinycplat_print_dec(rc);
    tinycplat_puts(" comp=");

    tinycplat_print_dec((long)info->fail_component);
    tinycplat_puts(" exp=");
    tinycplat_print_hex(info->fail_expected);
    tinycplat_puts(" act=");
    tinycplat_print_hex(info->fail_actual);
    tinycplat_puts("\nFWENV-DETAIL ");
    tinycplat_puts(info->fail_detail);

    tinycplat_puts("\n");
    hang();
}

/* ---------------- the EL3 side: PSCI subset ---------------- */

/* Called from the vector entry with the register frame:
 * f[0..17] = x0..x17, f[18] = ELR, f[19] = SPSR,
 * f[20] = ESR.  The SMC result goes back in f[0].  The two
 * power-off class calls never return: the calling CPU is
 * parked here, in the constructor's EL3, for good. */
void ctor_exc(uint64_t *f)
{
    struct pen *pen = (struct pen *)PEN_ADDR;
    uint32_t ec = (uint32_t)((f[20] >> 26) & 0x3f);
    uint64_t fid;

    if (ec != 0x17) {              /* not an SMC64 */
        tinycplat_puts("FWENV-EL3-EXC esr=");
        tinycplat_print_hex(f[20]);
        tinycplat_puts(" elr=");
        tinycplat_print_hex(f[18]);
        tinycplat_puts("\n");
        hang();
    }
    fid = f[0];
    switch (fid) {
    case 0x84000000u:              /* PSCI_VERSION */
        f[0] = 0x10001;            /* PSCI 1.1 */
        return;
    case 0x8400000Au: {            /* PSCI_FEATURES */
        uint64_t q = f[1];
        f[0] = (q == 0x84000000u || q == 0x8400000Au ||
                q == 0x84000002u || q == 0x84000008u ||
                q == 0x84000009u) ? 0 : ~0ull;
        return;
    }
    case 0x84000002u:              /* CPU_OFF: park here */
        pen->parked = 1;
        tinycplat_dsb();
        hang();
    case 0x84000008u:              /* SYSTEM_OFF */
    case 0x84000009u:              /* SYSTEM_RESET */
        pen->svc_done = 1;
        tinycplat_dsb();
        hang();
    default:
        f[0] = ~0ull;              /* NOT_SUPPORTED */
        return;
    }
}

/* ---------------- the service channel (client half) ---------------- */

struct chan_state {
    struct chan_hdr *hdr;
    uint64_t seq;
    int ready_seen;

    int wait_svc_done;             /* single-machine shape:
                                    * also wait until the
                                    * service CPU is parked in
                                    * EL3 (its SYSTEM_OFF was
                                    * taken) before TF-A is
                                    * entered */

    int size_known[3];
    uint64_t size[3];
    uint64_t got[3];
    uint32_t fnv[3];
    int reported[3];
};

static void chan_barrier(void) { tinycplat_dmb(); }

/* One request/response round.  Returns 0 with *resp_len
 * set, or -1 when the server reported an error. */
static int chan_rpc(struct chan_state *cs, uint64_t op,
                    uint32_t comp, uint64_t offset,
                    uint64_t want, uint64_t *resp_len)
{
    struct chan_hdr *h = cs->hdr;
    if (!cs->ready_seen) {
        while (h->svc_ready != 1) tinycplat_cpu_relax();
        cs->ready_seen = 1;
    }
    cs->seq++;
    h->op = op;
    h->comp = comp;
    h->offset = offset;
    h->want = want;
    h->result = 0;
    h->resp_len = 0;
    chan_barrier();
    h->req_seq = cs->seq;
    chan_barrier();
    while (h->resp_seq != cs->seq) tinycplat_cpu_relax();
    chan_barrier();
    if (h->result != 0) return -1;
    *resp_len = h->resp_len;
    return 0;
}

static int chan_size(void *vctx, int comp, uint64_t *size)
{
    struct chan_state *cs = (struct chan_state *)vctx;
    uint64_t len;
    if (comp > 2) return -1;
    if (cs->size_known[comp]) {
        *size = cs->size[comp];
        return 0;
    }
    if (chan_rpc(cs, 1, comp, 0, 0, &len) != 0) return -1;
    cs->size[comp] = len;
    cs->size_known[comp] = 1;
    cs->fnv[comp] = 2166136261u;
    tinycplat_puts("FWENV-COMP-SIZE comp=");
    tinycplat_print_dec((long)comp);
    tinycplat_puts(" size=");
    tinycplat_print_dec((long)len);
    tinycplat_puts("\n");
    *size = len;
    return 0;
}

static uint32_t fnv1a(uint32_t h, const unsigned char *p, uint64_t n)
{
    uint64_t i;
    for (i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

/* The library's fetch callback: stream one component out
 * of the channel.  Short reads continue; a zero-length
 * response is end-of-source.  When the payload component
 * completes, the service is told to shut down and this
 * side waits until its CPU is parked in EL3 - the machine
 * must be single-CPU before TF-A is entered. */
static int chan_fetch(void *vctx, int comp, uint64_t offset,
                      void *vdst, uint64_t want,
                      uint64_t *got_out)
{
    struct chan_state *cs = (struct chan_state *)vctx;
    struct pen *pen = (struct pen *)PEN_ADDR;
    unsigned char *dst = (unsigned char *)vdst;

    volatile unsigned char *cdata =
        (volatile unsigned char *)((char *)cs->hdr + 0x1000);

    uint64_t done = 0;

    if (comp > 2) return -1;
    while (done < want) {
        uint64_t chunk = want - done;
        uint64_t len, i;
        if (chunk > CHAN_CHUNK) chunk = CHAN_CHUNK;
        if (chan_rpc(cs, 2, comp, offset + done, chunk, &len) != 0)
            return -1;
        if (len == 0) break;       /* end of source */
        if (len > chunk) return -1;

        for (i = 0; i < len; i++) dst[done + i] = cdata[i];


        cs->fnv[comp] = fnv1a(cs->fnv[comp], dst + done, len);
        done += len;
        if (len < chunk) break;    /* short read: source ended */
    }
    *got_out = done;
    cs->got[comp] += done;

    if (cs->size_known[comp] && !cs->reported[comp] &&
        cs->got[comp] == cs->size[comp]) {
        uint64_t dummy;
        cs->reported[comp] = 1;
        tinycplat_puts("FWENV-FETCHED comp=");
        tinycplat_print_dec((long)comp);
        tinycplat_puts(" bytes=");
        tinycplat_print_dec((long)cs->got[comp]);
        tinycplat_puts(" fnv=");
        tinycplat_print_hex(cs->fnv[comp]);
        tinycplat_puts("\n");
        if (comp == TINYCPLAT_FWENV_COMP_PAYLOAD) {
            if (chan_rpc(cs, 3, 0, 0, 0, &dummy) != 0)
                return -1;
            while (cs->hdr->done_flag != 1) tinycplat_cpu_relax();

            if (cs->wait_svc_done)
                while (pen->svc_done != 1) tinycplat_cpu_relax();

            tinycplat_puts("FWENV-SVC-DONE\n");
        }
    }
    return 0;
}

/* The service channel window is the shared memory of an
 * ivshmem PCI device (1af4:1110).  Nobody has enumerated
 * PCI yet at this point of the boot, so the constructor
 * finds the device in ECAM space and assigns its memory
 * BAR (BAR2) to CHAN_ADDR itself; the service side finds
 * whatever address its own kernel assigned the same BAR
 * through sysfs.  Both sides then share one 2 MiB window
 * backed by a single memory-backend file. */
#define ECAM_BASE 0x4010000000ul

static int pci_setup_chan(void)
{
    uint64_t dev;
    for (dev = 0; dev < 32; dev++) {
        volatile uint32_t *cfg = (volatile uint32_t *)
            (ECAM_BASE + (dev << 15));
        uint32_t id = cfg[0];
        uint32_t lo;
        if ((id & 0xFFFFu) != 0x1AF4u || (id >> 16) != 0x1110u)
            continue;
        lo = cfg[0x18 / 4];
        cfg[0x18 / 4] = (uint32_t)(CHAN_ADDR & 0xFFFFFFF0ul)
                        | (lo & 0xFu);
        cfg[0x1C / 4] = (uint32_t)(CHAN_ADDR >> 32);
        *(volatile uint16_t *)((char *)cfg + 0x04) |= 0x2u;
        tinycplat_dsb();
        return 0;
    }
    return -1;
}


/* ---------------- GIC security setup ----------------
 *
 * On a machine whose GICv3 has security extensions enabled
 * (GICD_CTLR.DS clear), interrupt grouping is secure-world
 * state: a non-secure write to GICD_IGROUPRn is dropped, a
 * non-secure write to GICR_IGROUPR0 is dropped, and the
 * non-secure set/clear bitmap writes (ISENABLER and
 * friends) are masked by the group register -- so a
 * non-secure kernel dropped onto a reset GIC cannot
 * program its own interrupt enables at all: every enable
 * write silently vanishes and no interrupt is ever
 * delivered.  Real EL3 firmware (TF-A's GICv3 driver)
 * therefore assigns the interrupts to non-secure Group 1
 * from EL3 before any non-secure code runs.  This stub
 * owns EL3 on this machine, so the same setup is its job:
 * distributor group registers for every SPI line and the
 * redistributor group register of each CPU the service
 * kernel may run on (waking each redistributor first, as
 * the architecture requires before its SGI frame is
 * touched). */

#define GICD_BASE      0x08000000ul
#define GICD_TYPER     0x0004
#define GICD_IGROUPR   0x0800
#define GICR_RD_BASE(c) (0x080A0000ul + (unsigned long)(c) * 0x20000ul)
#define GICR_WAKER     0x0014
#define GICR_IGROUPR0  0x10080        /* SGI frame + 0x80 */

static void gic_setup_ns_groups(int ncpus)
{
    uint32_t typer = *(volatile uint32_t *)(GICD_BASE + GICD_TYPER);
    int ngroups = (int)(typer & 0x1Fu) + 1;  /* 32 lines each */
    int i;

    for (i = 0; i < ngroups; i++)
        *(volatile uint32_t *)(GICD_BASE + GICD_IGROUPR
                               + 4u * (unsigned)i) = 0xFFFFFFFFu;
    for (i = 0; i < ncpus; i++) {
        volatile uint32_t *waker =
            (volatile uint32_t *)(GICR_RD_BASE(i) + GICR_WAKER);
        *waker = 0;                    /* ProcessorSleep = 0 */
        while (*waker & 0x4u)          /* ChildrenAsleep */
            ;
        *(volatile uint32_t *)(GICR_RD_BASE(i) + GICR_IGROUPR0) =
            0xFFFFFFFFu;
    }
    tinycplat_dsb();
}


/* ---------------- main ---------------- */

int main(void)
{
    extern char __bss_start, _end;
    struct cfg *cfg = (struct cfg *)CFG_ADDR;
    struct pen *pen = (struct pen *)PEN_ADDR;

    struct chan_hdr *hdr = (struct chan_hdr *)CHAN_ADDR;

    static struct chan_state cs;
    struct tinycplat_fwenv_options opts;
    struct tinycplat_fwenv_info info;

    int rc;

    memset(&__bss_start, 0, (unsigned long)(&_end - &__bss_start));
    tinycplat_console_bringup(0);
    ctor_set_vbar();

    pen->rel_flag = 0;
    pen->rel_entry = 0;
    pen->rel_arg0 = 0;
    pen->svc_done = 0;
    pen->parked = 0;
    tinycplat_dsb();

    if (cfg->mode == 3) {
        /* Diagnostic shape (not a product mode): this CPU
         * drops ITSELF into the service kernel through the
         * pen tail, with the kernel argument registers loaded
         * the way the pen loads them, to separate "the EL2
         * drop" from "the second CPU" when a service boot
         * stalls.  Never returns. */
        register uint64_t r0 asm("x0") = LINUX_DTB;
        register uint64_t r11 asm("x11") = LINUX_ENTRY;
        uint64_t regs[7];
        uint64_t v;

        gic_setup_ns_groups(1);

        tinycplat_puts("FWENV-LINUX-SELF\n");
        ctor_dump_regs(regs);
        tinycplat_puts("RST scr_el3="); tinycplat_print_hex(regs[0]); tinycplat_puts("\n");
        tinycplat_puts("RST cptr_el3="); tinycplat_print_hex(regs[1]); tinycplat_puts("\n");
        tinycplat_puts("RST icc_sre_el3="); tinycplat_print_hex(regs[2]); tinycplat_puts("\n");
        tinycplat_puts("RST mdcr_el3="); tinycplat_print_hex(regs[3]); tinycplat_puts("\n");
        tinycplat_puts("RST sctlr_el3="); tinycplat_print_hex(regs[4]); tinycplat_puts("\n");
        tinycplat_puts("RST hcr_el2="); tinycplat_print_hex(regs[5]); tinycplat_puts("\n");
        tinycplat_puts("RST cnthctl_el2="); tinycplat_print_hex(regs[6]); tinycplat_puts("\n");
        v = *(volatile uint32_t *)0x08000000ul;          /* GICD_CTLR */
        tinycplat_puts("RST gicd_ctlr="); tinycplat_print_hex(v); tinycplat_puts("\n");
        v = *(volatile uint32_t *)0x080A0014ul;          /* GICR_WAKER cpu0 */
        tinycplat_puts("RST gicr_waker0="); tinycplat_print_hex(v); tinycplat_puts("\n");
        asm volatile("" : : "r"(r0), "r"(r11));
        fwenv_pen_tail();
    }

    tinycplat_puts("FWENV-BOOT mode=");
    tinycplat_print_dec((long)cfg->mode);
    tinycplat_puts("\n");

    memset(&opts, 0, sizeof(opts));

    memset(&info, 0, sizeof(info));

    if (cfg->mode == 2) {
        /* Single-machine fetch: the service Linux runs on
         * the second CPU of THIS machine, released through
         * the pen into the kernel the loader staged at
         * LINUX_ENTRY (DTB at LINUX_DTB); the channel
         * window is the reserved DRAM range at
         * CHAN_LOCAL_ADDR.  The protocol over the window
         * is the same one the two-machine shape speaks. */
        gic_setup_ns_groups(2);
        hdr = (struct chan_hdr *)CHAN_LOCAL_ADDR;
        memset((void *)hdr, 0, sizeof(*hdr));
        hdr->magic = CHAN_MAGIC;
        tinycplat_dsb();
        pen->rel_entry = LINUX_ENTRY;
        pen->rel_arg0 = LINUX_DTB;
        tinycplat_dsb();
        pen->rel_flag = 2;         /* affinity 1 + 1 */
        tinycplat_dsb();
        ctor_sev();
        memset(&cs, 0, sizeof(cs));
        cs.hdr = hdr;
        cs.wait_svc_done = 1;
        opts.source = TINYCPLAT_FWENV_SRC_FETCH;
        opts.fetch = chan_fetch;
        opts.component_size = chan_size;
        opts.source_ctx = &cs;
        tinycplat_puts("FWENV-SVC-RELEASED\n");
        tinycplat_puts("FWENV-CHAN-READY\n");
    } else if (cfg->mode == 1) {
        static const uint64_t stage[3] =
            { STAGE_TFA, STAGE_RMM, STAGE_PAY };
        int i;
        opts.source = TINYCPLAT_FWENV_SRC_MEMORY;
        for (i = 0; i < 3; i++) {
            opts.image[i].base = (const void *)stage[i];
            opts.image[i].size = cfg->sz[i];
        }
        tinycplat_puts("FWENV-SOURCE memory\n");
    } else {
        /* The service Linux runs in its own machine (see
         * run_fwenv.sh); the constructor only has to make
         * the shared channel window addressable and post
         * the magic.  The server polls for the magic and
         * answers over the window; chan_size waits for its
         * ready flag. */

        hdr = (struct chan_hdr *)CHAN_ADDR;

        if (pci_setup_chan() != 0) {
            tinycplat_puts("FWENV-NOCHAN\n");
            hang();
        }
        memset((void *)hdr, 0, sizeof(*hdr));
        hdr->magic = CHAN_MAGIC;
        tinycplat_dsb();
        memset(&cs, 0, sizeof(cs));
        cs.hdr = hdr;
        opts.source = TINYCPLAT_FWENV_SRC_FETCH;
        opts.fetch = chan_fetch;
        opts.component_size = chan_size;
        opts.source_ctx = &cs;
        tinycplat_puts("FWENV-CHAN-READY\n");
    }


    /* Parameter-discipline probe: a field set for the
     * source that was not selected must be refused by
     * name, before anything is constructed (the info
     * stage stays EMPTY). */
    if (cfg->mode == 1) {
        opts.fetch = chan_fetch;   /* a fetch field, set
                                    * under SRC_MEMORY */
        rc = tinycplat_fwenv_build(&opts, &info);
        if (rc != TINYCPLAT_FWENV_E_INVAL ||
            info.fail_rc != TINYCPLAT_FWENV_E_INVAL ||
            info.fail_expected != 0 ||
            info.fail_actual != (uint64_t)chan_fetch ||
            info.stage != TINYCPLAT_FWENV_EMPTY) {
            tinycplat_puts("FWENV-DISC-BAD\n");
            fail_fw(rc, &info);
        }
        opts.fetch = 0;
        tinycplat_puts("FWENV-DISC-OK\n");
    } else {
        opts.image[0].size = 1;    /* a memory field, set
                                    * under SRC_FETCH */
        rc = tinycplat_fwenv_build(&opts, &info);
        if (rc != TINYCPLAT_FWENV_E_INVAL ||
            info.fail_rc != TINYCPLAT_FWENV_E_INVAL ||
            info.fail_component != 0 ||
            info.fail_expected != 0 || info.fail_actual != 1 ||
            info.stage != TINYCPLAT_FWENV_EMPTY) {
            tinycplat_puts("FWENV-DISC-BAD\n");
            fail_fw(rc, &info);
        }
        opts.image[0].size = 0;
        tinycplat_puts("FWENV-DISC-OK\n");
    }

    rc = tinycplat_fwenv_build(&opts, &info);
    fail_fw(rc, &info);            /* build returns only

                                    * on failure */
}
