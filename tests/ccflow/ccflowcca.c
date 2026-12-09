/* ccflowcca.c - the CCA host driver of the unified
 * confidential-computing flow's acceptance run (round 192).
 *
 * This payload is the non-secure host (BL33 under TF-A with
 * RME, TF-RMM resident): it builds one realm whose initial
 * image is the flow's fixed boot item - the guest kernel,
 * the ramfs that carries the checker and the manifest, and
 * the device tree - measured page by page into the realm
 * initial measurement (RIM) by RMI_DATA_CREATE, fills the
 * rest of the realm's RAM with unmeasured pages, maps the
 * root filesystem image into the realm's unprotected IPA
 * half (the checker verifies it against the manifest
 * before anything unverified runs; it is deliberately not
 * measured), activates the realm and runs it, answering
 * what a Linux guest asks of its host: emulated PL011 and
 * GIC distributor/redistributor behind MMIO exits, timer
 * interrupts re-presented through the REC's list registers,
 * PSCI, and RIPAS changes the guest's own realm support
 * requests.
 *
 * The flow it drives is tinycplat-ccflow.h's, unchanged:
 * measured launch of the fixed boot item, in-guest
 * verification by the one checker, handover to the agent,
 * fail-stop on any mismatch (the realm powers itself off
 * from the checker; this driver only reports what it saw).
 * Markers: CCFLOWCCA-* for the driver's own evidence; the
 * guest's CCCHK/CCAGT lines arrive on the same serial line
 * through the emulated UART.
 *
 * The guest kernel is the 6.14 CCA guest kernel (see
 * cc-boot/kernel-cca614.fragment for why the realm device
 * model needs the guest's own realm support); the ramfs,
 * checker, manifest and agent are the shared cc-boot ones.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycsecfw.h"

#include "ccflowcca-image.h" /* generated: kernel, ramfs,
                              * dtb and rootfs byte arrays */

/* The none-target runtime archives carry no mem* family;
 * a freestanding payload supplies its own. */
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

/* Host memory plan (QEMU virt DRAM 0x40000000..; TF-A and
 * the RMM live below 0x42000000, this image at 0x60000000).
 * The realm pool is one delegated range: descriptor, root
 * RTT, one data granule per realm RAM page in IPA order,
 * the REC, spare granules for intermediate RTTs, and the
 * SRO delegated stock.  The undelegated stock lives apart,
 * past the pool. */
#define POOL        0x80000000ull
#define RAM_SIZE    0x2000000ull /* 32 MiB of realm RAM */
#define RAM_PAGES   (RAM_SIZE / GRAN)
#define IDX_DATA    2ull
#define IDX_REC     (IDX_DATA + RAM_PAGES)
#define IDX_SPARE   (IDX_REC + 1)
#define N_SPARE     128ull
#define IDX_DSTOCK  (IDX_SPARE + N_SPARE)
#define N_DSTOCK    64ull
#define POOL_GRANULES (IDX_DSTOCK + N_DSTOCK)
#define USTOCK      (POOL + 0x8000000ull)
#define USTOCK_GRANULES 64ull

#define REALM_IPA_BITS 40
#define IPA_SHARED_BIT (1ull << (REALM_IPA_BITS - 1))

/* Realm IPA layout: RAM at 0; the kernel Image at 0, the
 * ramfs right after it (2 MiB aligned), the DTB at
 * DTB_IPA; the root filesystem image at ROOTFS_IPA in the
 * protected half's numbering, mapped in the unprotected
 * half at ROOTFS_IPA + IPA_SHARED_BIT. */
#define DTB_IPA     0x1800000ull
#define ROOTFS_IPA  RAM_SIZE

static uint64_t ramfs_ipa; /* set from the kernel's size */

extern char __bss_start[];
extern char _end[];

static int failures;

void host_boot(void)
{
    /* Zero .bss with word stores, not a byte loop: this
     * payload's .bss carries the 8 MiB rootfs staging
     * buffer, and the byte-at-a-time loop this function
     * inherited measured ~23 KB/s under TCG - the payload
     * spent its whole harness window zeroing memory and
     * never reached its first print (the round-165/174
     * payloads carry kilobytes of .bss, where the same
     * loop is invisible).  The local memset above is
     * byte-wise too, so the loop is written out here with
     * 8-byte stores and a byte tail; __bss_start and _end
     * are page-aligned in this link, so the tail is empty
     * in practice. */
    uint64_t *w = (uint64_t *)__bss_start;
    uint64_t *wtop = (uint64_t *)_end;
    char *p;

    while (w < wtop)
        *w++ = 0;
    for (p = (char *)w; p < _end; ++p)
        *p = 0;
    (void)main();
    for (;;) { }
}

static void check(int cond, const char *what)
{
    if (!cond) {
        tinycplat_puts("CCFLOWCCA-FAIL ");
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

static void system_off(void)
{
    struct tinycvirt_a64_smc_args a;
    int i;

    a.x[0] = 0x84000008u; /* PSCI_SYSTEM_OFF */
    for (i = 1; i < 8; i++)
        a.x[i] = 0;
    tinycvirt_a64_smc_call(&a);
    for (;;) { }
}

/* ----------------------------------------------------------------
 * Stateful RMI operations: the 2.0 manager answers some
 * commands INCOMPLETE with a memory request, driven with
 * OP_MEM_DONATE / OP_MEM_RECLAIM / OP_CONTINUE until the
 * command completes (the round-165 pattern, over raw SMC).
 * ---------------------------------------------------------------- */

struct sro_stock {
    uint64_t list;  /* address-list granule (host memory) */
    uint64_t dnext; /* next delegated stock granule */
    uint64_t dend;
    uint64_t unext; /* next undelegated stock granule */
    uint64_t uend;
};

static unsigned char sro_list_raw[0x2000];

static void stock_init(struct sro_stock *stock)
{
    stock->list = ((uint64_t)sro_list_raw + 0xfff) & ~0xfffull;
    stock->dnext = POOL + IDX_DSTOCK * GRAN;
    stock->dend = POOL + (IDX_DSTOCK + N_DSTOCK) * GRAN;
    stock->unext = USTOCK;
    stock->uend = USTOCK + USTOCK_GRANULES * GRAN;
}

static void raw_call(uint64_t fid, uint64_t x1, uint64_t x2,
                     uint64_t x3, uint64_t x4, uint64_t x5,
                     uint64_t res[4])
{
    struct tinycvirt_a64_smc_args a;
    int i;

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
    for (i = 0; i < 4; i++)
        res[i] = a.x[i];
}

/* Issue one command and drive its operation to completion.
 * Returns 0 or the command's packed status word. */
static int sro_drive(struct sro_stock *stock, uint64_t fid,
                     uint64_t x1, uint64_t x2, uint64_t x3,
                     uint64_t x4, uint64_t x5, uint64_t res[4])
{
    uint64_t handle = 0;
    uint64_t last_fid = fid;
    int guard;

    raw_call(fid, x1, x2, x3, x4, x5, res);
    for (guard = 0; guard < 512; guard++) {
        uint64_t status = res[0] & 0xff;
        uint64_t mem;

        if (status == 0)
            return 0;
        if (last_fid != TINYCSEC_RMI_OP_MEM_DONATE &&
            last_fid != TINYCSEC_RMI_OP_MEM_RECLAIM)
            handle = res[1];
        if (status == TINYCSEC_RMI_BUSY) {
            raw_call(TINYCSEC_RMI_OP_CONTINUE, handle, 0, 0,
                     0, 0, res);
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
            raw_call(TINYCSEC_RMI_OP_MEM_DONATE, handle,
                     stock->list, 1, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_MEM_DONATE;
            continue;
        }
        if (mem == 2) { /* reclaim */
            raw_call(TINYCSEC_RMI_OP_MEM_RECLAIM, handle,
                     stock->list, 512, 0, 0, res);
            last_fid = TINYCSEC_RMI_OP_MEM_RECLAIM;
            continue;
        }
        raw_call(TINYCSEC_RMI_OP_CONTINUE, handle, 0, 0, 0, 0,
                 res);
        last_fid = TINYCSEC_RMI_OP_CONTINUE;
    }
    return -92;
}

/* Create the intermediate RTT a failed call names, from
 * the spare cursor, and let the caller retry. */
static uint64_t spare_cur;

static int rtt_fix(struct sro_stock *stock, uint64_t rd,
                   uint64_t ipa, int packed_rc)
{
    uint64_t res[4];
    uint64_t level = ((packed_rc >> 8) & 0xff) + 1;
    uint64_t span;
    int rc2;

    if (level > 3)
        return packed_rc;
    span = 1ull << (12 + 9 * (4 - level));
    if (spare_cur >= POOL + (IDX_SPARE + N_SPARE) * GRAN)
        return -93;
    rc2 = sro_drive(stock, TINYCSEC_RMI_RTT_CREATE, rd,
                    spare_cur, ipa & ~(span - 1), level, 0, res);
    if (rc2 == 0)
        spare_cur += GRAN;
    return rc2;
}

/* Map one host page into the realm's unprotected (shared)
 * half.  This RMM (RMI v2.0) has no RTT_MAP_UNPROTECTED;
 * the operation is RTT_UNPROT_MAP (FID 0xC40001FB): a
 * range call driven by an address-set descriptor in host
 * memory - here a single descriptor (SZ 0 = level 3,
 * CNT 1, the host page address, state UNDELEGATED), with
 * the flags naming the single-descriptor form, Normal
 * write-back memory attributes and read/write stage-2
 * permissions.  The call is synchronous (no SRO handle);
 * it reports the next IPA in x1, which for one page must
 * be the page's end. */
#define RMI_RTT_UNPROT_MAP 0xc40001fbull

static unsigned char desc_raw[0x2000];

static int unprot_map_page(struct sro_stock *stock, uint64_t rd,
                           uint64_t host_pa, uint64_t ipa,
                           uint64_t res[4])
{
    uint64_t desc_pa = ((uint64_t)desc_raw + 0xfff) & ~0xfffull;
    uint64_t *desc = (uint64_t *)desc_pa;
    uint64_t flags = 1ull            /* OADDR_TYPE: SINGLE */
        | (5ull << 16)               /* MEMATTR: Normal WB */
        | (3ull << 19);              /* S2AP: read + write */

    (void)stock;
    *desc = (1ull << 62)             /* ST: UNDELEGATED */
        | (host_pa & ~0xfffull)      /* ADDR */
        | (1ull << 2);               /* CNT 1 (SZ 0) */
    raw_call(RMI_RTT_UNPROT_MAP, rd, ipa, ipa + GRAN, flags,
             desc_pa, res);
    if ((int)res[0] != 0)
        return (int)res[0];
    if (res[1] != ipa + GRAN)
        return -97;
    return 0;
}

/* ----------------------------------------------------------------
 * Device emulation behind MMIO exits.  The realm's stage 2
 * has no mapping for the device IPAs, so every access exits
 * (SYNC, data abort with ISV); the run loop decodes and
 * lands here.  Addresses arrive with the shared bit set
 * (the guest maps its devices in the unprotected half); it
 * is masked off before decoding.
 * ---------------------------------------------------------------- */

#define UART_BASE 0x09000000ull
#define GICD_BASE 0x08000000ull
#define GICR_BASE 0x080A0000ull

static uint32_t uart_regs[0x1000 / 4];
static uint32_t gicd_regs[0x10000 / 4];
static uint32_t gicr_regs[0x20000 / 4];

static uint64_t n_mmio_rd, n_mmio_wr, n_uart_chars,
                n_mmio_unknown;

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
        tinycplat_serial_putc((char)(v & 0xff));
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

static void mmio_do(uint64_t ipa, int is_write, uint64_t *value)
{
    uint64_t addr = ipa & ~IPA_SHARED_BIT;
    uint64_t v = *value;

    if (is_write)
        n_mmio_wr++;
    else
        n_mmio_rd++;
    if (addr >= UART_BASE && addr < UART_BASE + 0x1000) {
        if (is_write)
            uart_write(addr - UART_BASE, (uint32_t)v);
        else
            *value = uart_read(addr - UART_BASE);
        return;
    }
    if (addr >= GICD_BASE && addr < GICD_BASE + 0x10000) {
        if (is_write)
            gicd_write(addr - GICD_BASE, (uint32_t)v);
        else
            *value = gicd_read(addr - GICD_BASE);
        return;
    }
    if (addr >= GICR_BASE && addr < GICR_BASE + 0x20000) {
        if (is_write)
            gicr_write(addr - GICR_BASE, (uint32_t)v);
        else
            *value = gicr_read(addr - GICR_BASE);
        return;
    }
    n_mmio_unknown++;
    if (n_mmio_unknown <= 8) {
        tinycplat_puts("CCFLOWCCA-MMIO-UNKNOWN ipa=");
        tinycplat_print_hex(ipa);
        tinycplat_puts(is_write ? " write\n" : " read\n");
    }
    if (!is_write)
        *value = 0;
}

/* ----------------------------------------------------------------
 * Realm construction.
 * ---------------------------------------------------------------- */

static uint64_t rd_g, rec_g;
static uint64_t n_measured, n_unmeasured;
static uint64_t rmi_feat0;

/* granule-aligned staging for DATA_CREATE sources */
static unsigned char bounce_raw[0x2000];
static unsigned char *bounce_page;

static unsigned char *bounce(void)
{
    if (!bounce_page)
        bounce_page = (unsigned char *)
            (((uint64_t)bounce_raw + 0xfff) & ~0xfffull);
    return bounce_page;
}

/* One measured range: create every page, in IPA order,
 * creating intermediate RTTs as the manager asks. */
static int create_measured(struct sro_stock *stock, uint64_t rd,
                           const unsigned char *src, uint64_t ipa0,
                           uint64_t bytes)
{
    uint64_t res[4];
    uint64_t pages = (bytes + GRAN - 1) / GRAN;
    uint64_t i;

    for (i = 0; i < pages; i++) {
        uint64_t ipa = ipa0 + i * GRAN;
        uint64_t data = POOL + (IDX_DATA + ipa / GRAN) * GRAN;

        /* the source of a DATA_CREATE is a granule address:
         * the embedded image arrays are not granule-aligned,
         * so each page is staged through an aligned bounce
         * granule in ordinary host memory first */
        memcpy(bounce(), src + i * GRAN, GRAN);
        for (;;) {
            int rc = sro_drive(stock, TINYCSEC_RMI_DATA_CREATE,
                               rd, data, ipa,
                               (uint64_t)bounce(), 1, res);
            if (rc == 0)
                break;
            if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
                int rc2 = rtt_fix(stock, rd, ipa, rc);
                if (rc2 != 0) {
                    putx("CCFLOWCCA data rtt_create rc=",
                         (uint64_t)rc2);
                    return rc2;
                }
                continue;
            }
            putx("CCFLOWCCA data_create rc=", (uint64_t)rc);
            putx("CCFLOWCCA data_create ipa=", ipa);
            return rc;
        }
        n_measured++;
    }
    return 0;
}

static int realm_setup(struct sro_stock *stock,
                       struct tinycsec_rmi_realm_params *params,
                       struct tinycsec_rmi_rec_params *rec_params)
{
    uint64_t res[4];
    uint64_t rd = POOL, rtt = POOL + GRAN;
    uint64_t rec = POOL + IDX_REC * GRAN;
    uint64_t i;
    int rc;

    spare_cur = POOL + IDX_SPARE * GRAN;
    memset((void *)POOL, 0, POOL_GRANULES * GRAN);
    rc = tinycsec_rmi_granule_range_delegate(
        POOL, POOL + POOL_GRANULES * GRAN);
    if (rc != 0) {
        putx("CCFLOWCCA delegate rc=", (uint64_t)rc);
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
    rc = sro_drive(stock, TINYCSEC_RMI_REALM_CREATE, rd,
                   (uint64_t)params, 0, 0, 0, res);
    if (rc != 0) {
        putx("CCFLOWCCA realm_create rc=", (uint64_t)rc);
        return rc;
    }

    /* RIPAS over the whole RAM, driven by the cursor the
     * manager returns. */
    {
        uint64_t cur = 0;

        while (cur < RAM_SIZE) {
            rc = sro_drive(stock, TINYCSEC_RMI_RTT_INIT_RIPAS,
                           rd, cur, RAM_SIZE, 0, 0, res);
            if (rc != 0 &&
                (rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
                int rc2 = rtt_fix(stock, rd, cur, rc);
                if (rc2 != 0) {
                    putx("CCFLOWCCA ripas rtt_create rc=",
                         (uint64_t)rc2);
                    return rc2;
                }
                continue;
            }
            if (rc != 0) {
                putx("CCFLOWCCA init_ripas rc=", (uint64_t)rc);
                return rc;
            }
            if (res[1] <= cur || res[1] > RAM_SIZE)
                return -94;
            cur = res[1];
        }
    }

    /* The measured boot item: kernel, then ramfs, then the
     * device tree - one measured creation per granule, in
     * IPA order. */
    ramfs_ipa = (ccflow_kernel_size + 0x1fffff) & ~0x1fffffull;
    rc = create_measured(stock, rd, ccflow_kernel, 0,
                         ccflow_kernel_size);
    if (rc != 0)
        return rc;
    rc = create_measured(stock, rd, ccflow_ramfs, ramfs_ipa,
                         ccflow_ramfs_size);
    if (rc != 0)
        return rc;
    rc = create_measured(stock, rd, ccflow_dtb, DTB_IPA,
                         ccflow_dtb_size);
    if (rc != 0)
        return rc;

    /* Every remaining RAM granule, unmeasured: the same
     * data creation with the measure flag clear, content
     * copied from a zeroed source granule. */
    {
        static unsigned char zero_raw[0x2000];
        uint64_t zero_src = ((uint64_t)zero_raw + 0xfff) &
                            ~0xfffull;
        uint64_t kpages = (ccflow_kernel_size + GRAN - 1) / GRAN;
        uint64_t rpages = (ccflow_ramfs_size + GRAN - 1) / GRAN;
        uint64_t dpages = (ccflow_dtb_size + GRAN - 1) / GRAN;

        memset(zero_raw, 0, sizeof(zero_raw));
        for (i = 0; i < RAM_PAGES; i++) {
            uint64_t ipa = i * GRAN;
            uint64_t data;

            if (ipa < kpages * GRAN)
                continue;
            if (ipa >= ramfs_ipa && ipa < ramfs_ipa + rpages * GRAN)
                continue;
            if (ipa >= DTB_IPA && ipa < DTB_IPA + dpages * GRAN)
                continue;
            data = POOL + (IDX_DATA + i) * GRAN;
            for (;;) {
                rc = sro_drive(stock,
                               TINYCSEC_RMI_DATA_CREATE, rd,
                               data, ipa, zero_src, 0, res);
                if (rc == 0)
                    break;
                if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
                    int rc2 = rtt_fix(stock, rd, ipa, rc);
                    if (rc2 != 0) {
                        putx("CCFLOWCCA fill rtt_create rc=",
                             (uint64_t)rc2);
                        return rc2;
                    }
                    continue;
                }
                putx("CCFLOWCCA data_create(fill) rc=",
                     (uint64_t)rc);
                putx("CCFLOWCCA data_create(fill) ipa=", ipa);
                return rc;
            }
            n_unmeasured++;
        }
    }

    /* The root filesystem: host pages mapped into the
     * unprotected half at the address the device tree's
     * phram node names.  Not measured - the checker
     * verifies its contents against the manifest. */
    {
        static unsigned char rootfs_raw[CCFLOW_ROOTFS_MAX +
                                        0x1000];
        uint64_t base = ((uint64_t)rootfs_raw + 0xfff) &
                        ~0xfffull;
        uint64_t pages = (ccflow_rootfs_size + GRAN - 1) / GRAN;

        memcpy((void *)base, ccflow_rootfs, ccflow_rootfs_size);
        for (i = 0; i < pages; i++) {
            uint64_t ipa = ROOTFS_IPA + IPA_SHARED_BIT + i * GRAN;

            for (;;) {
                rc = unprot_map_page(stock, rd, base + i * GRAN,
                                     ipa, res);
                if (rc == 0)
                    break;
                if ((rc & 0xff) == TINYCSEC_RMI_ERROR_RTT) {
                    int rc2 = rtt_fix(stock, rd, ipa, rc);
                    if (rc2 != 0) {
                        putx("CCFLOWCCA map rtt_create rc=",
                             (uint64_t)rc2);
                        return rc2;
                    }
                    continue;
                }
                putx("CCFLOWCCA map_unprotected rc=",
                     (uint64_t)rc);
                putx("CCFLOWCCA map_unprotected ipa=", ipa);
                return rc;
            }
        }
        putx("CCFLOWCCA rootfs mapped pages=", pages);
    }

    memset(rec_params, 0, sizeof(*rec_params));
    rec_params->flags = 1; /* runnable */
    rec_params->mpidr = 0;
    rec_params->pc = 0;    /* the kernel Image base */
    rec_params->gprs[0] = DTB_IPA;
    rc = sro_drive(stock, TINYCSEC_RMI_REC_CREATE, rd, rec,
                   (uint64_t)rec_params, 0, 0, res);
    if (rc != 0) {
        putx("CCFLOWCCA rec_create rc=", (uint64_t)rc);
        return rc;
    }
    rc = sro_drive(stock, TINYCSEC_RMI_REALM_ACTIVATE, rd, 0,
                   0, 0, 0, res);
    if (rc != 0) {
        putx("CCFLOWCCA realm_activate rc=", (uint64_t)rc);
        return rc;
    }
    rd_g = rd;
    rec_g = rec;
    return 0;
}

/* ----------------------------------------------------------------
 * The run loop.
 * ---------------------------------------------------------------- */

struct exit_stats {
    uint64_t enters, sync, irq, fiq, psci, host_call, ripas,
             serror, other;
    int end_fid;
};

static int psci_complete(uint64_t rec, uint64_t status)
{
    uint64_t res[4];

    raw_call(TINYCSEC_RMI_PSCI_COMPLETE, rec, status, 0, 0, 0,
             res);
    return (int)res[0];
}

/* The exit block's fields past this tree's named layout
 * (the manager's own header carries them at these
 * offsets): timer state at 0x400, the pending RIPAS change
 * at 0x500, the host-call immediate at 0x600. */
#define EXIT_X(off) \
    (*(volatile uint64_t *)((char *)&run_g->exit + (off)))

static struct tinycsec_rmi_rec_run *run_g;

static int drive_realm(struct tinycsec_rmi_rec_run *run,
                       struct exit_stats *st)
{
    int guard = 0;

    memset(st, 0, sizeof(*st));
    memset(run, 0, sizeof(*run));
    run_g = run;
    for (;;) {
        int rc = tinycsec_rmi_rec_enter(rec_g, run);

        st->enters++;
        if (rc != 0) {
            putx("CCFLOWCCA rec_enter rc=", (uint64_t)rc);
            return -110;
        }
        if (++guard > 20000000) {
            tinycplat_puts("CCFLOWCCA-FAIL runaway run loop\n");
            return -111;
        }
        memset(&run->enter, 0, sizeof(run->enter));
        switch (run->exit.exit_reason) {
        case TINYCSEC_RMI_EXIT_SYNC: {
            uint64_t esr = run->exit.esr;
            uint64_t ec = esr >> 26;

            st->sync++;
            if (ec == 0x01) /* WFx: a nap; re-enter */
                continue;
            if ((ec == 0x24 || ec == 0x25) && (esr & (1u << 24))) {
                /* Data abort with ISV: emulated MMIO.  The
                 * write value arrives in exit.gprs[0], a
                 * read's value goes back in enter.gprs[0],
                 * and the entry must carry the EMUL_MMIO
                 * flag or the manager retries the
                 * instruction. */
                int wnr = (int)((esr >> 6) & 1);
                uint64_t ipa = ((run->exit.hpfar & ~0xfull) << 8) |
                               (run->exit.far & 0xfff);
                uint64_t v = run->exit.gprs[0];

                mmio_do(ipa, wnr, &v);
                if (!wnr)
                    run->enter.gprs[0] = v;
                run->enter.flags |= 1ull; /* EMUL_MMIO */
                continue;
            }
            tinycplat_puts("CCFLOWCCA-FAIL sync exit esr=");
            tinycplat_print_hex(esr);
            tinycplat_puts(" far=");
            tinycplat_print_hex(run->exit.far);
            tinycplat_puts("\n");
            return -112;
        }
        case TINYCSEC_RMI_EXIT_IRQ:
            st->irq++;
            /* The physical timer (PPI 30) is the interrupt
             * source this machine routes: present it to the
             * realm as a virtual interrupt on the next
             * entry. */
            run->enter.gicv3_lrs[0] = 30 | (1ull << 60) |
                                      (1ull << 62) |
                                      (0xa0ull << 48);
            continue;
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
                    ret = 0xffffffffffffffffull;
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
                putx("CCFLOWCCA psci_complete rc=",
                     (uint64_t)rc);
                putx("CCFLOWCCA psci fid=", fid);
                return -113;
            }
            continue;
        }
        case TINYCSEC_RMI_EXIT_HOST_CALL:
            st->host_call++;
            memset(&run->enter, 0, sizeof(run->enter));
            continue;
        case TINYCSEC_RMI_EXIT_RIPAS_CHANGE: {
            uint64_t base = EXIT_X(0x500);
            uint64_t top = EXIT_X(0x508);

            st->ripas++;
            /* The pages already exist (the whole RAM was
             * created up front); accept the change through
             * the manager's own call and re-enter. */
            rc = tinycsec_rmi_rtt_set_ripas(rd_g, rec_g, base,
                                            top);
            if (rc != 0) {
                putx("CCFLOWCCA set_ripas rc=", (uint64_t)rc);
                putx("CCFLOWCCA set_ripas base=", base);
                putx("CCFLOWCCA set_ripas top=", top);
                return -114;
            }
            continue;
        }
        case TINYCSEC_RMI_EXIT_SERROR:
            st->serror++;
            tinycplat_puts("CCFLOWCCA-FAIL serror exit\n");
            return -115;
        default:
            st->other++;
            putx("CCFLOWCCA-FAIL unexpected exit reason=",
                 run->exit.exit_reason);
            return -116;
        }
    }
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
    struct sro_stock stock;
    struct exit_stats st;
    uint32_t lower = 0, higher = 0, rmm_state = 0;
    uint64_t value = 0;
    int rc;

    stock_init(&stock);
    tinycplat_console_bringup(0);
    tinycplat_puts("CCFLOWCCA-BOOT host under TF-A, RMM resident\n");
    putx("CCFLOWCCA kernel_size=", ccflow_kernel_size);
    putx("CCFLOWCCA ramfs_size=", ccflow_ramfs_size);
    putx("CCFLOWCCA rootfs_size=", ccflow_rootfs_size);
    check(*(volatile uint32_t *)((char *)ccflow_kernel + 0x38) ==
              0x644d5241u,
          "kernel Image magic");
    check(*(volatile uint32_t *)ccflow_dtb == 0xedfe0dd0u,
          "dtb magic");

    rc = tinycsec_rmi_rmm_state_get(&rmm_state);
    if (rc == 0 && rmm_state == TINYCSEC_RMI_RMM_STATE_INIT)
        rc = tinycsec_rmi_rmm_activate();
    check(rc == 0, "RMM active");
    tinycplat_puts("CCFLOWCCA RMM-ACTIVE\n");

    rc = tinycsec_rmi_version((2u << 16) | 0u, &lower, &higher);
    check(rc == 0 && lower == ((2u << 16) | 0u),
          "RMI_VERSION 2.0 answered");
    rc = tinycsec_rmi_features(0, &value);
    rmi_feat0 = value;
    check(rc == 0, "RMI_FEATURES answered");

    rc = realm_setup(&stock, params, rec_params);
    check(rc == 0, "realm setup completes");
    if (rc == 0)
        tinycplat_puts("CCFLOWCCA-SETUP-OK\n");
    putx("CCFLOWCCA measured_pages=", n_measured);
    putx("CCFLOWCCA unmeasured_pages=", n_unmeasured);
    check(n_measured + n_unmeasured == RAM_PAGES,
          "every RAM granule created exactly once");

    rc = drive_realm(run, &st);
    check(rc == 0, "realm run completes");
    putx("CCFLOWCCA end_fid=", (uint64_t)st.end_fid);
    check(st.end_fid == 0x84000008,
          "realm ended by its own SYSTEM_OFF");
    if (rc == 0)
        tinycplat_puts("CCFLOWCCA-RUN-OK\n");
    tinycplat_puts("CCFLOWCCA-EXITS enters=");
    tinycplat_print_hex(st.enters);
    tinycplat_puts(" sync=");
    tinycplat_print_hex(st.sync);
    tinycplat_puts(" uart_chars=");
    tinycplat_print_hex(n_uart_chars);
    tinycplat_puts(" irq=");
    tinycplat_print_hex(st.irq);
    tinycplat_puts(" psci=");
    tinycplat_print_hex(st.psci);
    tinycplat_puts(" ripas=");
    tinycplat_print_hex(st.ripas);
    tinycplat_puts(" mmio_unknown=");
    tinycplat_print_hex(n_mmio_unknown);
    tinycplat_puts("\n");

    if (!failures)
        tinycplat_puts("CCFLOWCCA-OK\n");
    else
        tinycplat_puts("CCFLOWCCA-DONE-WITH-FAILURES\n");
    system_off();
    return 0;
}
