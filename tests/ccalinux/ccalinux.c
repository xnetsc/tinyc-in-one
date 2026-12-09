/* ccalinux.c - the round-188 host payload: boot a real
 * Linux kernel as a CCA realm guest and let it run as an
 * ordinary OS.
 *
 * The payload is BL33 under TF-A with RME (TF-RMM resident),
 * the same chair as round 165's ccarealm.  The realm is
 * built and driven through the library's layer-1 secure-
 * world face (tinycsec.h) - the face the round-170
 * convenience layer and the round-174 assistant face are
 * themselves built on.  In round 188 the two upper faces
 * could not express this boot (their REC parameters were
 * internal: both zeroed the entry GPRs), so the boot
 * protocol lived here, in the rig; round 194 gave both
 * faces an entry-state setting, and ccalinuxsvc.c /
 * ccalinuxcc.c in this directory drive the same boot
 * through them.  This payload remains the layer-1 leg:

 *
 *   - the image (a mainline >= 6.14 kernel with its
 *     initramfs embedded, built as a test fixture in the
 *     envs tree - never in this repo) is staged in host
 *     memory by the harness (QEMU loader devices) and is
 *     measured into the realm page by page;
 *   - a device tree the harness compiled is measured in
 *     at a fixed IPA and its address is handed to the
 *     kernel in x0, per the arm64 boot protocol;
 *   - the rest of the realm's 32 MiB of RAM is created
 *     unmeasured;
 *   - the run loop emulates what the device tree promises:
 *     the PL011 and the GICv3 distributor/redistributor
 *     answer through MMIO exits, PSCI queries are completed
 *     with this host's answers, a physical timer interrupt
 *     is re-presented to the realm as a virtual PPI, and
 *     the guest's own poweroff (PSCI SYSTEM_OFF) ends the
 *     run.
 *
 * The guest image's contents are the fixture's business,
 * not this program's: the payload knows sizes and
 * addresses, never what the bytes mean - beyond the arm64
 * Image header check any loader performs.
 *
 * Exit is PSCI SYSTEM_OFF through TF-A.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"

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

#define GRAN 0x1000ull

/* Host memory plan (QEMU virt DRAM at 0x40000000; TF-A and
 * the RMM below 0x42000000; this image at 0x60000000). */
#define POOL        0x80000000ull
#define IMG_KERNEL  0x90000000ull  /* staged by the harness */
#define IMG_DTB     0x91000000ull  /* staged by the harness */

/* Realm plan: 32 MiB of RAM at IPA 0.  The kernel Image
 * sits at IPA 0 (its own header's entry), the device tree
 * at a fixed IPA inside RAM, handed over in x0. */
#define RAM_SIZE    0x2000000ull
#define RAM_PAGES   (RAM_SIZE / GRAN)
#define DTB_IPA     0x1800000ull

/* Pool layout (granule indices): [0] rd, [1] root RTT,
 * [2 .. 2+RAM_PAGES) the data granules in IPA order, then
 * the REC, then spares for explicit RTT creation, then the
 * delegated donation stock.  The undelegated donation
 * stock lives 64 MiB into the pool area, outside the
 * delegated range. */
#define IDX_DATA    2ull
#define IDX_REC     (IDX_DATA + RAM_PAGES)
#define IDX_SPARE   (IDX_REC + 1)
#define N_SPARE     64ull
#define IDX_DSTOCK  (IDX_SPARE + N_SPARE)
#define N_DSTOCK    64ull
#define POOL_GRANULES (IDX_DSTOCK + N_DSTOCK)
#define USTOCK_OFF  0x4000000ull
#define USTOCK_GRANULES 512ull

#define REALM_IPA_BITS 40

static uint64_t rmi_feat0;
static int failures;

int main(void);

extern char __bss_start[];
extern char _end[];

void host_boot(void)
{
    char *p;

    for (p = __bss_start; p < _end; ++p)
        *p = 0;
    (void)main();
    for (;;) { }
}

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("CCALINUX-FAIL ");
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
 * Raw SMC helpers (as round 165's payload: for the calls
 * whose results the wrappers do not unpack).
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

static void stock_init(struct sro_stock *stock)
{
    stock->list = ((uint64_t)sro_list_raw + 0xfff) & ~0xfffull;
    stock->dnext = POOL + IDX_DSTOCK * GRAN;
    stock->dend = POOL + POOL_GRANULES * GRAN;
    stock->unext = POOL + USTOCK_OFF;
    stock->uend = POOL + USTOCK_OFF + USTOCK_GRANULES * GRAN;
}

/* Create the RTT the packed ERROR_RTT status names, from
 * the spare granules, and consume one spare. */
static int rtt_fix(struct rmi_io *io, struct sro_stock *stock,
                   uint64_t rd, uint64_t ipa, int packed_rc,
                   uint64_t *spare_io)
{
    uint64_t res[4];
    uint64_t level = ((packed_rc >> 8) & 0xff) + 1;
    uint64_t span;
    int rc2;

    if (level > 3)
        return packed_rc; /* not a missing-table error */
    /* The address is validated against the parent level's
     * entry span: 2^(12 + 9*(4 - level)) - a level-3 table
     * is installed by a level-2 entry spanning 2 MiB. */
    span = 1ull << (12 + 9 * (4 - level));

    if (*spare_io >= POOL + (IDX_SPARE + N_SPARE) * GRAN)
        return -93;
    /* The new table covers the whole block that contains
     * the address, so the address is aligned down to the
     * block span of the level being created (a level-3
     * table covers a 2 MiB block; an unaligned address is
     * an input error). */
    rc2 = sro_drive(io, stock, TINYCSEC_RMI_RTT_CREATE, rd,
                    *spare_io, ipa & ~(span - 1), level,
                    0, res);
    if (rc2 == 0)
        *spare_io += GRAN;
    return rc2;
}

/* ----------------------------------------------------------------
 * Device emulation behind MMIO exits.  The realm's stage 2
 * has no mapping for the device IPAs, so every access exits
 * (SYNC, data abort with ISV); the run loop decodes and
 * lands here.  Addresses arrive with or without the shared
 * bit (IPA bit 39) depending on how the guest mapped the
 * device; it is masked off before decoding.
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
            tinycplat_puts("CCALINUX-MMIO-UNKNOWN ipa=");
            tinycplat_print_hex(ipa);
            tinycplat_puts(is_write ? " write\n" : " read\n");
        }
    }
    if (!is_write)
        *value = 0;
    (void)size;
}

/* ----------------------------------------------------------------
 * Realm construction: the 2.0 sequence, generalised from
 * round 165's to a full Linux-sized RAM.  Every step that
 * extends the initial measurement is printed in the form
 * the harness's offline model replays.
 * ---------------------------------------------------------------- */

static uint64_t rd_g, rec_g;
static uint64_t n_created, n_unknown_created;

static int realm_setup_linux(struct rmi_io *io,
                             struct sro_stock *stock,
                             struct tinycsec_rmi_realm_params *params,
                             struct tinycsec_rmi_rec_params *rec_params)
{
    uint64_t res[4];
    uint64_t rd = POOL, rtt = POOL + GRAN;
    uint64_t rec = POOL + IDX_REC * GRAN;
    uint64_t spare = POOL + IDX_SPARE * GRAN;
    uint64_t i;
    int rc;

    memset((void *)POOL, 0, POOL_GRANULES * GRAN);
    rc = tinycsec_rmi_granule_range_delegate(
        POOL, POOL + POOL_GRANULES * GRAN);
    if (rc != 0) {
        putx("CCALINUX delegate rc=", (uint64_t)rc);
        return rc;
    }

    memset(params, 0, sizeof(*params));
    params->s2sz = REALM_IPA_BITS;
    params->algorithm = 0;
    params->rtt_base = rtt;
    params->rtt_level_start = 0;
    params->rtt_num_start = 1;
    params->vmid = 0;
    params->num_bps = (uint32_t)((rmi_feat0 >> 14) & 0x3f);
    params->num_wps = (uint32_t)((rmi_feat0 >> 20) & 0x3f);
    rc = sro_drive(io, stock, TINYCSEC_RMI_REALM_CREATE, rd,
                   (uint64_t)params, 0, 0, 0, res);
    if (rc != 0) {
        putx("CCALINUX realm_create rc=", (uint64_t)rc);
        return rc;
    }

    /* RIPAS over the whole RAM, driven by the cursor the
     * manager returns; each call's completed range is
     * printed - it is a measured step. */
    {
        uint64_t cur = 0;

        while (cur < RAM_SIZE) {
            rc = sro_drive(io, stock,
                           TINYCSEC_RMI_RTT_INIT_RIPAS, rd, cur,
                           RAM_SIZE, 0, 0, res);
            if (rc != 0 &&
                (rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
                int rc2 = rtt_fix(io, stock, rd, cur, rc,
                                  &spare);
                if (rc2 != 0) {
                    putx("CCALINUX ripas rtt_create rc=",
                         (uint64_t)rc2);
                    return rc2;
                }
                continue;
            }
            if (rc != 0) {
                putx("CCALINUX init_ripas rc=", (uint64_t)rc);
                return rc;
            }
            tinycplat_puts("CCALINUX RIPAS base=");
            tinycplat_print_hex(cur);
            tinycplat_puts(" top=");
            tinycplat_print_hex(res[1]);
            tinycplat_puts("\n");
            if (res[1] <= cur || res[1] > RAM_SIZE)
                return -94;
            cur = res[1];
        }
    }

    /* Measured content: the kernel Image at IPA 0, then
     * the device tree at DTB_IPA - one measured data
     * creation per granule, in IPA order within each
     * range.  The ranges are printed for the model. */
    {
        uint64_t kpages = (kernel_size + GRAN - 1) / GRAN;
        uint64_t dpages = (dtb_size + GRAN - 1) / GRAN;
        uint64_t ranges[2][3]; /* src, ipa, pages */
        int r;

        ranges[0][0] = IMG_KERNEL;
        ranges[0][1] = 0;
        ranges[0][2] = kpages;
        ranges[1][0] = IMG_DTB;
        ranges[1][1] = DTB_IPA;
        ranges[1][2] = dpages;
        for (r = 0; r < 2; r++) {
            tinycplat_puts("CCALINUX MEASURED src=");
            tinycplat_print_hex(ranges[r][0]);
            tinycplat_puts(" ipa=");
            tinycplat_print_hex(ranges[r][1]);
            tinycplat_puts(" pages=");
            tinycplat_print_hex(ranges[r][2]);
            tinycplat_puts("\n");
            for (i = 0; i < ranges[r][2]; i++) {
                uint64_t ipa = ranges[r][1] + i * GRAN;
                uint64_t data = POOL + (IDX_DATA + ipa / GRAN) *
                                GRAN;

                for (;;) {
                    rc = sro_drive(io, stock,
                                   TINYCSEC_RMI_DATA_CREATE, rd,
                                   data, ipa,
                                   ranges[r][0] + i * GRAN,
                                   1 /* measure */, res);
                    if (rc == 0)
                        break;
                    if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
                        int rc2;

                        putx("CCALINUX data_create rtt err packed=",
                             (uint64_t)rc);
                        putx("CCALINUX data_create rtt err ipa=",
                             ipa);
                        rc2 = rtt_fix(io, stock, rd, ipa,
                                      rc, &spare);
                        if (rc2 != 0) {
                            putx("CCALINUX data rtt_create rc=",
                                 (uint64_t)rc2);
                            return rc2;
                        }
                        continue;
                    }
                    putx("CCALINUX data_create rc=",
                         (uint64_t)rc);
                    putx("CCALINUX data_create ipa=", ipa);
                    return rc;
                }
                n_created++;
            }
        }
    }

    /* Every remaining RAM granule, unmeasured.  The 2.0
     * interface has no separate unknown-create command
     * (the 1.0 FID answers SMC_UNK from this manager):
     * an unmeasured page is the same data creation with
     * the measure flag clear, its content copied from a
     * zeroed source granule.  The creations still extend
     * the initial measurement (with a zero content hash),
     * so the count is printed for the offline model, in
     * sequence position. */
    {
        static unsigned char zero_raw[0x2000];
        uint64_t zero_src = ((uint64_t)zero_raw + 0xfff) &
                            ~0xfffull;

        memset(zero_raw, 0, sizeof(zero_raw));
        for (i = 0; i < RAM_PAGES; i++) {
            uint64_t ipa = i * GRAN;
            uint64_t data;

            if (ipa < ((kernel_size + GRAN - 1) / GRAN) * GRAN)
                continue;
            if (ipa >= DTB_IPA &&
                ipa < DTB_IPA +
                    ((dtb_size + GRAN - 1) / GRAN) * GRAN)
                continue;
            data = POOL + (IDX_DATA + i) * GRAN;
            for (;;) {
                rc = sro_drive(io, stock,
                               TINYCSEC_RMI_DATA_CREATE, rd,
                               data, ipa, zero_src, 0 /* no
                               measure */, res);
                if (rc == 0)
                    break;
                if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
                    int rc2 = rtt_fix(io, stock, rd, ipa, rc,
                                      &spare);
                    if (rc2 != 0) {
                        putx("CCALINUX unmeasured rtt_create rc=",
                             (uint64_t)rc2);
                        return rc2;
                    }
                    continue;
                }
                putx("CCALINUX data_create(unmeasured) rc=",
                     (uint64_t)rc);
                putx("CCALINUX data_create(unmeasured) ipa=", ipa);
                return rc;
            }
            n_unknown_created++;
        }
        tinycplat_puts("CCALINUX UNMEASURED pages=");
        tinycplat_print_hex(n_unknown_created);
        tinycplat_puts("\n");
    }

    memset(rec_params, 0, sizeof(*rec_params));
    rec_params->flags = 1; /* runnable */
    rec_params->mpidr = 0;
    rec_params->pc = 0;    /* the kernel Image base */
    rec_params->gprs[0] = DTB_IPA; /* the arm64 boot protocol */
    rc = sro_drive(io, stock, TINYCSEC_RMI_REC_CREATE, rd, rec,
                   (uint64_t)rec_params, 0, 0, res);
    if (rc != 0) {
        putx("CCALINUX rec_create rc=", (uint64_t)rc);
        return rc;
    }
    tinycplat_puts("CCALINUX REC flags=");
    tinycplat_print_hex(rec_params->flags);
    tinycplat_puts(" pc=");
    tinycplat_print_hex(rec_params->pc);
    tinycplat_puts(" gprs0=");
    tinycplat_print_hex(rec_params->gprs[0]);
    tinycplat_puts("\n");

    rc = sro_drive(io, stock, TINYCSEC_RMI_REALM_ACTIVATE, rd,
                   0, 0, 0, 0, res);
    if (rc != 0) {
        putx("CCALINUX realm_activate rc=", (uint64_t)rc);
        return rc;
    }
    rd_g = rd;
    rec_g = rec;
    return 0;
}

/* ----------------------------------------------------------------
 * The run loop: enter the REC, answer what the realm asks
 * of its host, re-enter.  Ends when the realm powers itself
 * off (or resets); anything the loop does not understand
 * fails by name with the exit record printed.
 * ---------------------------------------------------------------- */

struct exit_stats {
    uint64_t enters, sync, irq, fiq, psci, host_call, ripas,
             serror, other;
    uint64_t last_cntp_ctl;
    int      end_fid; /* PSCI fid that ended the run */
};

static int drive_linux(struct tinycsec_rmi_rec_run *run,
                       struct exit_stats *st)
{
    int guard = 0;

    memset(st, 0, sizeof(*st));
    memset(run, 0, sizeof(*run));
    for (;;) {
        int rc;

        rc = tinycsec_rmi_rec_enter(rec_g, run);
        st->enters++;
        if (rc != 0) {
            putx("CCALINUX rec_enter rc=", (uint64_t)rc);
            return -110;
        }
        if (++guard > 8000000) {
            tinycplat_puts("CCALINUX-FAIL runaway run loop\n");
            return -111;
        }
        /* The payload stays silent while the realm runs:
         * its prints share the UART with the guest's
         * console, and an interleaved host line would
         * corrupt the guest's own records (the harness
         * transcribes the attestation token from them).
         * Exit statistics are printed once, at the end. */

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
            if (st->sync <= 4) {
                putx("CCALINUX sync esr=", esr);
                putx("CCALINUX sync far=", run->exit.far);
            }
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
                 * 2.0 completion protocol: the write value
                 * arrives in exit.gprs[0], a read's value
                 * goes back in enter.gprs[0], and the entry
                 * must carry the EMUL_MMIO flag (bit 0) or
                 * the manager retries the instruction.
                 * The manager itself masks and sign-extends
                 * the returned value into the target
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
            tinycplat_puts("CCALINUX-FAIL sync exit esr=");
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
            int end = 0;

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
            rc = psci_complete(rec_g, ret);
            if (rc != 0) {
                putx("CCALINUX psci_complete rc=",
                     (uint64_t)rc);
                putx("CCALINUX psci fid=", fid);
                return -113;
            }
            (void)end;
            continue;
        }
        case TINYCSEC_RMI_EXIT_HOST_CALL: {
            uint32_t imm = *(volatile uint32_t *)
                ((char *)&run->exit + 0x600);

            st->host_call++;
            putx("CCALINUX-CRUMB imm=", imm);
            memset(&run->enter, 0, sizeof(run->enter));
            continue;
        }
        case TINYCSEC_RMI_EXIT_RIPAS_CHANGE: {
            uint64_t base = *(volatile uint64_t *)
                ((char *)&run->exit + 0x500);
            uint64_t top = *(volatile uint64_t *)
                ((char *)&run->exit + 0x508);

            st->ripas++;
            /* The pages already exist (the whole RAM was
             * created up front); accept the change through
             * the manager's own call and re-enter. */
            rc = tinycsec_rmi_rtt_set_ripas(rd_g, rec_g, base,
                                            top);
            if (rc != 0) {
                putx("CCALINUX set_ripas rc=", (uint64_t)rc);
                putx("CCALINUX set_ripas base=", base);
                putx("CCALINUX set_ripas top=", top);
                return -114;
            }
            continue;
        }
        case TINYCSEC_RMI_EXIT_SERROR:
            st->serror++;
            tinycplat_puts("CCALINUX-FAIL serror exit\n");
            return -115;
        default:
            st->other++;
            putx("CCALINUX-FAIL unexpected exit reason=",
                 run->exit.exit_reason);
            return -116;
        }
    }
}

/* ----------------------------------------------------------------
 * Teardown: round 165's lifecycle, over the full RAM.
 * ---------------------------------------------------------------- */

static int teardown(struct rmi_io *io, struct sro_stock *stock)
{
    uint64_t res[4];
    struct tinycvirt_a64_smc_args t;
    uint64_t ub;
    int rc, j;

    for (j = 0; j < 8; j++)
        t.x[j] = 0;
    t.x[0] = 0xC4000201u; /* RMI_REALM_TERMINATE */
    t.x[1] = rd_g;
    raw_smc(&t);
    putx("CCALINUX realm_terminate answer=", t.x[0]);
    check(t.x[0] == 0, "realm terminated");

    rc = sro_drive(io, stock, TINYCSEC_RMI_REC_DESTROY, rec_g,
                   0, 0, 0, 0, res);
    check(rc == 0, "REC destroyed");

    ub = 0;
    rc = 0;
    while (ub < RAM_SIZE) {
        rc = sro_drive(io, stock, TINYCSEC_RMI_RTT_DATA_UNMAP,
                       rd_g, ub, RAM_SIZE, 0, 0, res);
        if (rc != 0)
            break;
        if (res[1] <= ub || res[1] > RAM_SIZE)
            break;
        ub = res[1];
    }
    if (rc != 0)
        putx("CCALINUX data_unmap rc=", (uint64_t)rc);
    check(rc == 0 && ub == RAM_SIZE, "realm data unmapped");
    putx("CCALINUX unmapped_top=", ub);

    {
        uint64_t chunk;

        for (chunk = 0; chunk < RAM_SIZE; chunk += 0x200000) {
            rc = sro_drive(io, stock, TINYCSEC_RMI_RTT_DESTROY,
                           rd_g, chunk, 3, 0, 0, res);
            if (rc != 0) {
                putx("CCALINUX rtt_destroy L3 rc=",
                     (uint64_t)rc);
                putx("CCALINUX rtt_destroy L3 ipa=", chunk);
                break;
            }
        }
        check(rc == 0, "level-3 tables destroyed");
    }
    rc = sro_drive(io, stock, TINYCSEC_RMI_RTT_DESTROY, rd_g, 0,
                   2, 0, 0, res);
    check(rc == 0, "level-2 table destroyed");
    rc = sro_drive(io, stock, TINYCSEC_RMI_RTT_DESTROY, rd_g, 0,
                   1, 0, 0, res);
    check(rc == 0, "level-1 table destroyed");

    rc = sro_drive(io, stock, TINYCSEC_RMI_REALM_DESTROY, rd_g,
                   0, 0, 0, 0, res);
    check(rc == 0, "realm destroyed");
    rc = tinycsec_rmi_granule_range_undelegate(
        POOL, POOL + POOL_GRANULES * GRAN);
    check(rc == 0, "pool range undelegated");
    return failures ? -1 : 0;
}

/* ---------------------------------------------------------------- */

int main(void)
{
    static unsigned char params_raw[0x2000];
    static unsigned char rec_params_raw[0x2000];
    static unsigned char run_raw[0x4000];
    struct tinycsec_rmi_realm_params *params =
        (struct tinycsec_rmi_realm_params *)
        (((uint64_t)params_raw + 0xfff) & ~0xfffull);
    struct tinycsec_rmi_rec_params *rec_params =
        (struct tinycsec_rmi_rec_params *)
        (((uint64_t)rec_params_raw + 0xfff) & ~0xfffull);
    struct tinycsec_rmi_rec_run *run =
        (struct tinycsec_rmi_rec_run *)
        (((uint64_t)run_raw + 0xfff) & ~0xfffull);
    struct rmi_io io;
    struct sro_stock stock;
    struct exit_stats st;
    uint32_t lower = 0, higher = 0, rmm_state = 0;
    uint64_t value = 0;
    uint32_t magic, dtb_magic;
    uint64_t hdr_image_size;
    int rc;

    io.call = io_direct_call;
    stock_init(&stock);

    tinycplat_console_bringup(0);
    tinycplat_puts("CCALINUX-BOOT host under TF-A, RMM resident\n");

    /* The loader's sanity check: the arm64 Image header
     * and the device tree header, read from the staged
     * bytes themselves. */
    magic = *(volatile uint32_t *)(IMG_KERNEL + 0x38);
    hdr_image_size = *(volatile uint64_t *)(IMG_KERNEL + 0x10);
    dtb_magic = *(volatile uint32_t *)IMG_DTB;
    putx("CCALINUX-IMAGE kernel_size=", kernel_size);
    putx("CCALINUX-IMAGE header_image_size=", hdr_image_size);
    putx("CCALINUX-IMAGE dtb_size=", dtb_size);
    check(magic == 0x644d5241u, "kernel Image magic (ARM\\x64)");
    check(dtb_magic == 0xedfe0dd0u, "dtb magic (0xd00dfeed BE)");
    check(hdr_image_size <= RAM_SIZE, "image fits the realm RAM");
    check(DTB_IPA + dtb_size <= RAM_SIZE, "dtb fits the realm RAM");

    rc = tinycsec_rmi_rmm_state_get(&rmm_state);
    check(rc == 0 && rmm_state == TINYCSEC_RMI_RMM_STATE_INIT,
          "RMM reports INIT before activation");
    rc = tinycsec_rmi_rmm_activate();
    check(rc == 0, "RMM_ACTIVATE succeeds");
    rc = tinycsec_rmi_rmm_state_get(&rmm_state);
    check(rc == 0 && rmm_state == TINYCSEC_RMI_RMM_STATE_ACTIVE,
          "RMM reports ACTIVE after activation");
    putx("CCALINUX RMM-ACTIVE state=", rmm_state);

    rc = tinycsec_rmi_version((2u << 16) | 0u, &lower, &higher);
    check(rc == 0 && lower == ((2u << 16) | 0u),
          "RMI_VERSION 2.0 answered by the RMM");
    putx("CCALINUX RMI-VERSION-OK lower=", lower);

    rc = tinycsec_rmi_features(0, &value);
    rmi_feat0 = value;
    check(rc == 0, "RMI_FEATURES answered by the RMM");
    putx("CCALINUX RMI-FEATURES-OK reg0=", value);

    rc = realm_setup_linux(&io, &stock, params, rec_params);
    check(rc == 0, "realm setup completes");
    if (rc == 0)
        tinycplat_puts("CCALINUX-SETUP-OK\n");
    putx("CCALINUX created_measured=", n_created);
    putx("CCALINUX created_unknown=", n_unknown_created);
    check(n_created + n_unknown_created == RAM_PAGES,
          "every RAM granule created exactly once");

    /* Audit the stage-2 the manager built: every
     * RAM page must read back ASSIGNED with the backing
     * granule this payload assigned to it. */
    if (rc == 0) {
        uint64_t res[4];
        uint64_t i, anomalies = 0;

        for (i = 0; i < RAM_PAGES; i++) {
            uint64_t ipa = i * GRAN;
            uint64_t want = POOL + (IDX_DATA + i) * GRAN;
            int arc = sro_drive(&io, &stock,
                                TINYCSEC_RMI_RTT_READ_ENTRY,
                                rd_g, ipa, 3, 0, 0, res);

            if (arc != 0 || res[2] != 1 || res[3] != want) {
                if (anomalies < 8) {
                    putx("CCALINUX S2-ANOMALY ipa=", ipa);
                    putx("CCALINUX S2-ANOMALY rc=",
                         (uint64_t)arc);
                    putx("CCALINUX S2-ANOMALY state=", res[2]);
                    putx("CCALINUX S2-ANOMALY pa=", res[3]);
                }
                anomalies++;
            }
        }
        putx("CCALINUX S2-AUDIT anomalies=", anomalies);
    }

    rc = drive_linux(run, &st);
    check(rc == 0, "realm run completes");
    putx("CCALINUX end_fid=", (uint64_t)st.end_fid);
    check(st.end_fid == 0x84000008,
          "realm ended by its own SYSTEM_OFF");
    if (rc == 0)
        tinycplat_puts("CCALINUX-RUN-OK\n");
    tinycplat_puts("CCALINUX-EXITS enters=");
    tinycplat_print_hex(st.enters);
    tinycplat_puts(" sync=");
    tinycplat_print_hex(st.sync);
    tinycplat_puts(" mmio_rd=");
    tinycplat_print_hex(n_mmio_rd);
    tinycplat_puts(" mmio_wr=");
    tinycplat_print_hex(n_mmio_wr);
    tinycplat_puts(" uart_chars=");
    tinycplat_print_hex(n_uart_chars);
    tinycplat_puts(" irq=");
    tinycplat_print_hex(st.irq);
    tinycplat_puts(" psci=");
    tinycplat_print_hex(st.psci);
    tinycplat_puts(" host_call=");
    tinycplat_print_hex(st.host_call);
    tinycplat_puts(" ripas=");
    tinycplat_print_hex(st.ripas);
    tinycplat_puts(" mmio_unknown=");
    tinycplat_print_hex(n_mmio_unknown);
    tinycplat_puts("\n");
    putx("CCALINUX last_cntp_ctl=", st.last_cntp_ctl);

    rc = teardown(&io, &stock);
    if (rc == 0)
        tinycplat_puts("CCALINUX-TEARDOWN-OK\n");

    if (!failures)
        tinycplat_puts("CCALINUX-OK\n");
    else
        tinycplat_puts("CCALINUX-DONE-WITH-FAILURES\n");
    system_off();
    return 0;
}
