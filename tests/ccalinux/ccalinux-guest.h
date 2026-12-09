/* ccalinux-guest.h - round 194: the parts of the round-188
 * Linux realm boot that do not depend on which face built
 * the realm: the composed guest image, the device
 * emulation behind the MMIO exits (PL011, GIC distributor
 * and redistributor), the REC run loop that presents the
 * virtual timer tick and completes the emulated accesses,
 * and the stage-2 audit.  ccalinux.c (round 188) carries
 * its own copies and drives them with a realm it built
 * through the layer-1 face; ccalinuxsvc.c and
 * ccalinuxcc.c include this header and drive the same
 * pieces with the realm objects the assistant face and
 * the convenience layer lend for the purpose.
 *
 * The including file defines CCA_PFX (its marker prefix)
 * before the include, and includes tinycplat.h,
 * tinycvirt.h and tinycsec.h first. */
#ifndef CCALINUX_GUEST_H
#define CCALINUX_GUEST_H

#include "ccalinux-image.h" /* generated: image sizes */

void *memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = (unsigned char)c;
    return dst;
}

void *memcpy(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = s[i];
    return dst;
}

void *memmove(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    unsigned long i;

    if (d == s)
        return dst;
    if (d < s) {
        for (i = 0; i < n; i++)
            d[i] = s[i];
    } else {
        for (i = n; i > 0; i--)
            d[i - 1] = s[i - 1];
    }
    return dst;
}

int memcmp(const void *a, const void *b, unsigned long n)
{
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    unsigned long i;

    for (i = 0; i < n; i++)
        if (x[i] != y[i])
            return x[i] < y[i] ? -1 : 1;
    return 0;
}

#define GRAN 0x1000ull

/* Host memory plan (QEMU virt DRAM at 0x40000000; TF-A and
 * the RMM below 0x42000000; this image at 0x60000000). */
#define IMG_KERNEL  0x90000000ull  /* staged by the harness */
#define IMG_DTB     0x91000000ull  /* staged by the harness */
#define IMG_BUF     0xA0000000ull  /* the composed image */
#define AUDIT_POOL  0xA4000000ull  /* the audit's own stock */
#define POOL_FACE   0xA8000000ull  /* the faces' granule pool */
#define POOL_FACE_SIZE 0x2200000ull

/* Realm plan: 32 MiB of RAM at IPA 0.  The kernel Image
 * sits at IPA 0 (its own header's entry), the device tree
 * at a fixed IPA inside RAM, handed over in x0. */
#define RAM_SIZE    0x2000000ull
#define RAM_PAGES   (RAM_SIZE / GRAN)
#define DTB_IPA     0x1800000ull

#define REALM_IPA_BITS 40

static int failures;

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts(CCA_PFX "-FAIL ");
        tinycplat_puts(what);
        tinycplat_puts("\n");
        failures++;
    }
}

static void putx(const char *label, uint64_t v)
{
    tinycplat_puts(label);
    tinycplat_print_hex(v);
    tinycplat_puts("\n");
}

/* ----------------------------------------------------------------
 * Raw SMC helpers (round 165's shape: for the calls whose
 * results the wrappers do not unpack).
 * ---------------------------------------------------------------- */

static void raw_smc(struct tinycvirt_a64_smc_args *a)
{
    tinycvirt_a64_smc_call(a);
}

static int psci_complete(uint64_t rec, uint64_t status)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = TINYCSEC_RMI_PSCI_COMPLETE;
    a.x[1] = rec;
    a.x[2] = status;
    for (i = 3; i < 8; i++)
        a.x[i] = 0;
    raw_smc(&a);
    if (a.x[0] == ~0ull)
        return TINYCSEC_E_NO_RMM;
    return (int)a.x[0];
}

static void system_off(void)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = 0x84000008u; /* PSCI_SYSTEM_OFF */
    for (i = 1; i < 8; i++)
        a.x[i] = 0;
    raw_smc(&a);
    for (;;) { }
}

/* ----------------------------------------------------------------
 * The RMI 2.0 stateful-operation driver (round 165's,
 * direct transport): a command may answer INCOMPLETE with
 * a handle and a memory request; drive it with
 * OP_MEM_DONATE / OP_MEM_RECLAIM / OP_CONTINUE to the end.
 * The faces run their own copies of this protocol for the
 * realm's construction; this one serves the audit below,
 * which reads the built stage 2 back entry by entry.
 * ---------------------------------------------------------------- */

struct rmi_io {
    void (*call)(uint64_t fid, uint64_t x1, uint64_t x2,
                 uint64_t x3, uint64_t x4, uint64_t x5,
                 uint64_t res[4]);
};

struct sro_stock {
    uint64_t list;  /* address-list home (host memory) */
    uint64_t dnext; /* next delegated stock granule */
    uint64_t dend;
    uint64_t unext; /* next undelegated stock granule */
    uint64_t uend;
};

static void io_direct_call(uint64_t fid, uint64_t x1, uint64_t x2,
                           uint64_t x3, uint64_t x4, uint64_t x5,
                           uint64_t res[4])
{
    struct tinycvirt_a64_smc_args a;

    memset(&a, 0, sizeof(a));
    a.x[0] = fid;
    a.x[1] = x1;
    a.x[2] = x2;
    a.x[3] = x3;
    a.x[4] = x4;
    a.x[5] = x5;
    tinycvirt_a64_smc_call(&a);
    if (a.x[0] == ~0ull) {
        res[0] = (uint64_t)TINYCSEC_E_NO_RMM;
        res[1] = res[2] = res[3] = 0;
        return;
    }
    res[0] = a.x[0];
    res[1] = a.x[1];
    res[2] = a.x[2];
    res[3] = a.x[3];
}

static int sro_drive(struct rmi_io *io, struct sro_stock *stock,
                     uint64_t fid, uint64_t x1, uint64_t x2,
                     uint64_t x3, uint64_t x4, uint64_t x5,
                     uint64_t res[4])
{
    uint64_t handle = 0;
    uint64_t last_fid = fid;
    int guard;

    io->call(fid, x1, x2, x3, x4, x5, res);
    for (guard = 0; guard < 4096; guard++) {
        uint64_t status = res[0] & 0xff;
        uint64_t mem;

        if (status == 0)
            return 0;
        if (last_fid != TINYCSEC_RMI_OP_MEM_DONATE &&
            last_fid != TINYCSEC_RMI_OP_MEM_RECLAIM)
            handle = res[1];
        if (status == TINYCSEC_RMI_BUSY) {
            io->call(TINYCSEC_RMI_OP_CONTINUE, handle, 0, 0, 0,
                     0, res);
            last_fid = TINYCSEC_RMI_OP_CONTINUE;
            continue;
        }
        if (status != TINYCSEC_RMI_INCOMPLETE)
            return (int)res[0];
        mem = (res[0] >> 8) & 3;
        if (mem == 1) { /* donate */
            uint64_t req = res[2];
            uint64_t blk = req & 3;
            uint64_t cnt = (req >> 2) & 0x3fff;
            uint64_t mstate = (req >> 17) & 3;
            uint64_t base;
            uint64_t *listp = (uint64_t *)stock->list;

            if (blk != 0 || cnt == 0)
                return -90;
            if (mstate == 1) {
                if (stock->unext + cnt * GRAN > stock->uend)
                    return -91;
                base = stock->unext;
                stock->unext += cnt * GRAN;
            } else {
                if (stock->dnext + cnt * GRAN > stock->dend)
                    return -91;
                base = stock->dnext;
                stock->dnext += cnt * GRAN;
            }
            listp[0] = base | (cnt << 2) |
                       ((mstate == 1 ? 1ull : 0ull) << 62);
            io->call(TINYCSEC_RMI_OP_MEM_DONATE, handle,
                     stock->list, 1, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_MEM_DONATE;
            continue;
        }
        if (mem == 2) { /* reclaim */
            io->call(TINYCSEC_RMI_OP_MEM_RECLAIM, handle,
                     stock->list, 512, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_MEM_RECLAIM;
            continue;
        }
        io->call(TINYCSEC_RMI_OP_CONTINUE, handle, 0, 0, 0, 0,
                 res);
        last_fid = TINYCSEC_RMI_OP_CONTINUE;
    }
    return -92;
}

static unsigned char sro_list_raw[0x2000];

static void audit_stock_init(struct sro_stock *stock)
{
    stock->list = ((uint64_t)sro_list_raw + 0xfff) & ~0xfffull;
    stock->dnext = AUDIT_POOL;
    stock->dend = AUDIT_POOL + 0x100000ull;
    stock->unext = AUDIT_POOL + 0x100000ull;
    stock->uend = AUDIT_POOL + 0x120000ull;
}

/* ----------------------------------------------------------------
 * The composed guest image: the kernel Image at offset 0,
 * the device tree at DTB_IPA, zeros elsewhere - the byte
 * content both faces load, granule for granule, and the
 * offline model replays.  The loader's sanity checks read
 * the staged fixtures themselves (round 188's).
 * ---------------------------------------------------------------- */

static void compose_image(void)
{
    uint32_t magic, dtb_magic;
    uint64_t hdr_image_size;

    magic = *(volatile uint32_t *)(IMG_KERNEL + 0x38);
    hdr_image_size = *(volatile uint64_t *)(IMG_KERNEL + 0x10);
    dtb_magic = *(volatile uint32_t *)IMG_DTB;
    putx(CCA_PFX "-IMAGE kernel_size=", kernel_size);
    putx(CCA_PFX "-IMAGE header_image_size=", hdr_image_size);
    putx(CCA_PFX "-IMAGE dtb_size=", dtb_size);
    check(magic == 0x644d5241u, "kernel Image magic (ARM64)");
    check(dtb_magic == 0xedfe0dd0u, "dtb magic (0xd00dfeed BE)");
    check(hdr_image_size <= RAM_SIZE, "image fits the realm RAM");
    check(DTB_IPA + dtb_size <= RAM_SIZE,
          "dtb fits the realm RAM");

    memset((void *)IMG_BUF, 0, (unsigned long)RAM_SIZE);
    memcpy((void *)IMG_BUF, (const void *)IMG_KERNEL,
           kernel_size);
    memcpy((void *)(IMG_BUF + DTB_IPA), (const void *)IMG_DTB,
           dtb_size);
}

/* ----------------------------------------------------------------
 * Device emulation behind MMIO exits (round 188's, verbatim
 * in behaviour).  The realm's stage 2 has no mapping for
 * the device IPAs, so every access exits (SYNC, data abort
 * with ISV); the run loop decodes and lands here.
 * Addresses arrive with or without the shared bit (IPA
 * bit 39) depending on how the guest mapped the device; it
 * is masked off before decoding.
 * ---------------------------------------------------------------- */

#define IPA_SHARED_BIT (1ull << (REALM_IPA_BITS - 1))

#define UART_BASE 0x09000000ull
#define GICD_BASE 0x08000000ull
#define GICR_BASE 0x080A0000ull

static uint32_t uart_regs[0x1000 / 4];
static uint32_t gicd_regs[0x10000 / 4];
static uint32_t gicr_regs[0x20000 / 4];

static uint64_t n_mmio_rd, n_mmio_wr, n_uart_chars, n_mmio_unknown;
static uint64_t unknown_ipa_seen[8];
static int n_unknown_ipa;

static uint32_t uart_read(uint64_t off)
{
    switch (off) {
    case 0x00: return 0;                 /* DR: no input */
    case 0x04: return 0;                 /* RSR */
    case 0x18: return 0x90;              /* FR: TXFE|RXFE */
    case 0x3c: return 0;                 /* RIS */
    case 0x40: return 0;                 /* MIS */
    case 0xfe0: return 0x11;             /* PeriphID0 */
    case 0xfe4: return 0x10;             /* PeriphID1 */
    case 0xfe8: return 0x14;             /* PeriphID2 */
    case 0xfec: return 0x00;             /* PeriphID3 */
    case 0xff0: return 0x0d;             /* CellID0 */
    case 0xff4: return 0xf0;             /* CellID1 */
    case 0xff8: return 0x05;             /* CellID2 */
    case 0xffc: return 0xb1;             /* CellID3 */
    default:
        if (off < 0x1000)
            return uart_regs[off / 4];
        return 0;
    }
}

static void uart_write(uint64_t off, uint32_t v)
{
    if (off == 0x00) {                   /* DR */
        char c = (char)(v & 0xff);

        tinycplat_serial_putc(c);
        n_uart_chars++;
        return;
    }
    if (off == 0x44)                     /* ICR: clear-only */
        return;
    if (off < 0x1000)
        uart_regs[off / 4] = v;
}

static uint32_t gicd_read(uint64_t off)
{
    switch (off) {
    case 0x004: return 0x00000001;       /* TYPER: 64 INTIDs */
    case 0x008: return 0x0000043b;       /* IIDR */
    case 0x00c: return 0;                /* TYPER2 */
    case 0x010: return 0;                /* STATUSR */
    case 0xffd0: return 0x0d;            /* CIDR0 */
    case 0xffd4: return 0xf0;            /* CIDR1 */
    case 0xffd8: return 0x05;            /* CIDR2 */
    case 0xffdc: return 0xb1;            /* CIDR3 */
    case 0xffe8: return 0x30;            /* PIDR2: archrev 3 */
    default:
        if (off < 0x10000)
            return gicd_regs[off / 4];
        return 0;
    }
}

static void gicd_write(uint64_t off, uint32_t v)
{
    if (off == 0xf00)                    /* SGIR: no SGIs */
        return;
    if (off < 0x10000)
        gicd_regs[off / 4] = v;
}

static uint32_t gicr_read(uint64_t off)
{
    switch (off) {
    case 0x004: return 0x0000043b;       /* IIDR */
    case 0x008: return 0x10;             /* TYPER: Last, CPU 0 */
    case 0x00c: return 0;                /* TYPER high */
    case 0x010: return 0;                /* STATUSR */
    case 0x014: return 0;                /* WAKER: awake */
    case 0xffd0: return 0x0d;            /* CIDR0 */
    case 0xffd4: return 0xf0;            /* CIDR1 */
    case 0xffd8: return 0x05;            /* CIDR2 */
    case 0xffdc: return 0xb1;            /* CIDR3 */
    case 0xffe8: return 0x30;            /* PIDR2: archrev 3 */
    default:
        if (off < 0x20000)
            return gicr_regs[off / 4];
        return 0;
    }
}

static void gicr_write(uint64_t off, uint32_t v)
{
    if (off < 0x20000)
        gicr_regs[off / 4] = v;
}

/* Handle one emulated-MMIO access.  ipa is the full realm
 * IPA from the exit block; size is 1, 2, 4 or 8 bytes;
 * value carries write data in, read data out. */
static void mmio_do(uint64_t ipa, int is_write, int size,
                    uint64_t *value)
{
    uint64_t addr = ipa & ~IPA_SHARED_BIT;
    uint64_t v = *value;

    if (is_write)
        n_mmio_wr++;
    else
        n_mmio_rd++;
    if (addr >= UART_BASE && addr < UART_BASE + 0x1000) {
        uint64_t off = addr - UART_BASE;

        if (is_write)
            uart_write(off, (uint32_t)v);
        else
            *value = uart_read(off);
        return;
    }
    if (addr >= GICD_BASE && addr < GICD_BASE + 0x10000) {
        uint64_t off = addr - GICD_BASE;

        if (is_write)
            gicd_write(off, (uint32_t)v);
        else
            *value = gicd_read(off);
        return;
    }
    if (addr >= GICR_BASE && addr < GICR_BASE + 0x20000) {
        uint64_t off = addr - GICR_BASE;

        if (is_write)
            gicr_write(off, (uint32_t)v);
        else
            *value = gicr_read(off);
        return;
    }
    n_mmio_unknown++;
    {
        int i, known = 0;

        for (i = 0; i < n_unknown_ipa; i++)
            if (unknown_ipa_seen[i] == ipa)
                known = 1;
        if (!known && n_unknown_ipa < 8) {
            unknown_ipa_seen[n_unknown_ipa++] = ipa;
            tinycplat_puts(CCA_PFX "-MMIO-UNKNOWN ipa=");
            tinycplat_print_hex(ipa);
            tinycplat_puts(is_write ? " write\n" : " read\n");
        }
    }
    if (!is_write)
        *value = 0;
    (void)size;
}

/* ----------------------------------------------------------------
 * The run loop (round 188's drive, with the realm object's
 * descriptor and execution context as parameters - the
 * two-layer interleave: the realm was built by an upper
 * face, the run is driven through the layer-1 face the
 * upper faces lend the object from).  The payload stays
 * silent while the realm runs except on failure: its
 * prints share the UART with the guest's console, and an
 * interleaved host line would corrupt the guest's own
 * records (the harness transcribes the attestation token
 * from them).  Exit statistics are the caller's to print,
 * once, at the end.
 * ---------------------------------------------------------------- */

struct exit_stats {
    uint64_t enters, sync, irq, fiq, psci, host_call, ripas,
             serror, other;
    uint64_t last_cntp_ctl;
    int      end_fid; /* PSCI fid that ended the run */
};

static int drive_guest(struct tinycsec_rmi_rec_run *run,
                       struct exit_stats *st,
                       uint64_t rd, uint64_t rec)
{
    int guard = 0;

    memset(st, 0, sizeof(*st));
    memset(run, 0, sizeof(*run));
    for (;;) {
        int rc;

        rc = tinycsec_rmi_rec_enter(rec, run);
        st->enters++;
        if (rc != 0) {
            putx(CCA_PFX "-FAIL rec_enter rc=", (uint64_t)rc);
            return -110;
        }
        if (++guard > 8000000) {
            tinycplat_puts(CCA_PFX "-FAIL runaway run loop\n");
            return -111;
        }

        /* The entry half is this program's to compose for
         * the next entry; clear it, then let the branch
         * below leave in it what the exit asks for (an
         * MMIO read's value, an injected interrupt).  The
         * exit half is a separate block and stays readable. */
        memset(&run->enter, 0, sizeof(run->enter));
        /* Ask the manager to trap WFI to the host (entry
         * flags bit 2): a realm left to wait inside the
         * manager for its virtual timer can wait forever,
         * because the timer's interrupt is the host's to
         * inject.  Trapping the idle wait lets the host
         * present the tick (below) and re-enter.  WFE is
         * not trapped: the guest's lock waits use it in
         * hot paths and the manager's internal yield is
         * the fast path for those. */
        run->enter.flags |= (1ull << 2);
        switch (run->exit.exit_reason) {
        case TINYCSEC_RMI_EXIT_SYNC: {
            uint64_t esr = run->exit.esr;
            uint64_t ec = esr >> 26;

            st->sync++;
            if (ec == 0x01) {
                /* WFx exit.  For WFI (ISS bit 0 set) the
                 * realm is idle-waiting: present the
                 * virtual timer interrupt (PPI 27) on the
                 * next entry so a guest asleep on a tick
                 * wakes, runs its tick, and re-checks what
                 * it was waiting for.  For WFE just
                 * re-enter. */
                if (esr & 1u) {
                    run->enter.gicv3_lrs[0] =
                        27 | (1ull << 60) | (1ull << 62) |
                        (0xa0ull << 48);
                }
                continue;
            }
            if ((ec == 0x24 || ec == 0x25) && (esr & (1u << 24))) {
                /* Data abort with ISV: emulated MMIO.  The
                 * 2.0 completion protocol (named in
                 * tinycsec.h at TINYCSEC_RMI_REC_ENTRY_
                 * EMUL_MMIO): the write value arrives in
                 * exit.gprs[0], a read's value goes back
                 * in enter.gprs[0], and the entry must
                 * carry the EMUL_MMIO flag or the manager
                 * retries the instruction.  The manager
                 * itself masks and sign-extends the
                 * returned value into the target
                 * register. */
                int size = 1 << ((esr >> 22) & 3);
                int wnr = (int)((esr >> 6) & 1);
                uint64_t ipa = ((run->exit.hpfar & ~0xfull) << 8) |
                               (run->exit.far & 0xfff);
                uint64_t v = run->exit.gprs[0];

                mmio_do(ipa, wnr, size, &v);
                if (!wnr)
                    run->enter.gprs[0] = v;
                run->enter.flags |=
                    TINYCSEC_RMI_REC_ENTRY_EMUL_MMIO;
                continue;
            }
            tinycplat_puts(CCA_PFX "-FAIL sync exit esr=");
            tinycplat_print_hex(esr);
            tinycplat_puts(" far=");
            tinycplat_print_hex(run->exit.far);
            tinycplat_puts("\n");
            return -112;
        }
        case TINYCSEC_RMI_EXIT_IRQ: {
            uint64_t ctl = *(volatile uint64_t *)
                ((char *)&run->exit + 0x400);

            st->irq++;
            st->last_cntp_ctl = ctl;
            /* The only physical interrupt source this
             * machine routes is the arch timer: present
             * it to the realm as the virtual timer
             * interrupt (PPI 27) on the next entry - that
             * is the interrupt the guest's clockevent
             * device runs on (the timer node's third
             * interrupt); the physical PPI (30) is not
             * what drives the guest's tick, and a guest
             * waiting on a tick never wakes without it. */
            run->enter.gicv3_lrs[0] = 27 | (1ull << 60) |
                                      (1ull << 62) |
                                      (0xa0ull << 48);
            continue;
        }
        case TINYCSEC_RMI_EXIT_FIQ:
            st->fiq++;
            continue;
        case TINYCSEC_RMI_EXIT_PSCI: {
            uint64_t fid = run->exit.gprs[0];
            uint64_t ret;

            st->psci++;
            switch (fid) {
            case 0x84000008u: /* SYSTEM_OFF */
            case 0x84000009u: /* SYSTEM_RESET */
            case 0x84000002u: /* CPU_OFF */
                /* Notifications in 2.0: the manager has
                 * already marked the REC not runnable. */
                st->end_fid = (int)fid;
                return 0;
            case 0x84000000u: /* VERSION */
                ret = 0x00010001u; /* PSCI v1.1 */
                break;
            case 0x8400000au: /* FEATURES */
                switch (run->exit.gprs[1]) {
                case 0x84000000u: case 0x8400000au:
                case 0x84000002u: case 0xc4000003u:
                case 0xc4000004u: case 0x84000008u:
                case 0x84000009u: case 0xc4000001u:
                    ret = 0;
                    break;
                default:
                    ret = 0xffffffffffffffffull; /* NOT_SUPPORTED */
                    break;
                }
                break;
            case 0xc4000004u: /* AFFINITY_INFO */
                ret = 0; /* ON */
                break;
            case 0xc4000003u: /* CPU_ON: no second REC */
                ret = 0xfffffffffffffffeull; /* ALREADY_ON */
                break;
            case 0xc4000001u: /* CPU_SUSPEND */
                ret = 0;
                break;
            default:
                ret = 0xffffffffffffffffull; /* NOT_SUPPORTED */
                break;
            }
            rc = psci_complete(rec, ret);
            if (rc != 0) {
                putx(CCA_PFX "-FAIL psci_complete rc=",
                     (uint64_t)rc);
                putx(CCA_PFX "-FAIL psci fid=", fid);
                return -113;
            }
            continue;
        }
        case TINYCSEC_RMI_EXIT_HOST_CALL:
            st->host_call++;
            continue;
        case TINYCSEC_RMI_EXIT_RIPAS_CHANGE: {
            uint64_t base = *(volatile uint64_t *)
                ((char *)&run->exit + 0x500);
            uint64_t top = *(volatile uint64_t *)
                ((char *)&run->exit + 0x508);

            st->ripas++;
            /* The pages already exist (the whole RAM was
             * created up front); accept the change through
             * the manager's own call and re-enter. */
            rc = tinycsec_rmi_rtt_set_ripas(rd, rec, base,
                                            top);
            if (rc != 0) {
                putx(CCA_PFX "-FAIL set_ripas rc=",
                     (uint64_t)rc);
                putx(CCA_PFX "-FAIL set_ripas base=", base);
                putx(CCA_PFX "-FAIL set_ripas top=", top);
                return -114;
            }
            continue;
        }
        case TINYCSEC_RMI_EXIT_SERROR:
            st->serror++;
            tinycplat_puts(CCA_PFX "-FAIL serror exit\n");
            return -115;
        default:
            st->other++;
            putx(CCA_PFX "-FAIL unexpected exit reason=",
                 run->exit.exit_reason);
            return -116;
        }
    }
}

/* ----------------------------------------------------------------
 * The stage-2 audit (round 188's, over whichever pool the
 * face used): every RAM page must read back ASSIGNED with
 * the backing granule the face's layout assigns to it -
 * pool + (2 + i) granules, in IPA order, in both faces.
 * Returns the anomaly count.
 * ---------------------------------------------------------------- */

static uint64_t s2_audit(uint64_t rd, uint64_t pool)
{
    struct rmi_io io;
    struct sro_stock stock;
    uint64_t res[4];
    uint64_t i, anomalies = 0;

    io.call = io_direct_call;
    audit_stock_init(&stock);
    for (i = 0; i < RAM_PAGES; i++) {
        uint64_t ipa = i * GRAN;
        uint64_t want = pool + (2 + i) * GRAN;
        int arc = sro_drive(&io, &stock,
                            TINYCSEC_RMI_RTT_READ_ENTRY,
                            rd, ipa, 3, 0, 0, res);

        if (arc != 0 || res[2] != 1 || res[3] != want) {
            if (anomalies < 8) {
                putx(CCA_PFX "-S2-ANOMALY ipa=", ipa);
                putx(CCA_PFX "-S2-ANOMALY rc=",
                     (uint64_t)arc);
                putx(CCA_PFX "-S2-ANOMALY state=", res[2]);
                putx(CCA_PFX "-S2-ANOMALY pa=", res[3]);
            }
            anomalies++;
        }
    }
    putx(CCA_PFX "-S2-AUDIT anomalies=", anomalies);
    return anomalies;
}

#endif /* CCALINUX_GUEST_H */
