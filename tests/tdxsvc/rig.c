/* rig.c - the tdxsvc acceptance rig: test doubles for the
 * two things the flat side of the TDX assistant face talks
 * to, in one flat payload.
 *
 *   - The service machine (tinycvirt_svc_machine_*): the real
 *     x86_64 service machine is named not-implemented in this
 *     tree, so the rig supplies the contract's other side - a
 *     static channel window and a dispatcher that runs when
 *     the client pumps.  The dispatcher answers the handshake
 *     intents itself and hands the TDX intents to the real
 *     tdxcd core (service-image/src/tdxcd-core.c, linked in),
 *     bound to memory: images are buffers the payload
 *     registered by name, the data area is the window's, and
 *     the quote exchange is a recording double.  This is the
 *     svcd + tdxcd pair with the guest, the rings' transport
 *     and the relay socket replaced by direct calls; the
 *     protocol, the core and the client are the shipped ones.
 *
 *   - The SEAMCALL transport: a recording mock module.  It
 *     logs every leaf with its operands, answers
 *     TDH.SYS.INFO with a TDCS size of two pages, folds a
 *     mock MRTD (rig.h states the fold), answers TDH.MNG.RD
 *     for the MRTD fields from that fold, and can be armed to
 *     refuse one named leaf with a named status word, or to
 *     answer every leaf VMfailInvalid (no module present).
 *
 * The doubles stand in for a service VM and a TDX module;
 * neither exists in this environment.  What the rig proves
 * is the protocol, the call sequence and the bookkeeping -
 * the evidence grade the round's CHECK states.
 */
#include "rig.h"
#include "tinycsvc-proto.h"
#include "tinycvirt-svc-int.h"
#include "tinycvirt-tdx.h"
#include "tdxcd-core.h"

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* ---------------------------------------------------------- */
/* The channel window and the dispatcher                       */
/* ---------------------------------------------------------- */

/* The window sits at a fixed address outside the payload
 * image, the way the real service machine places it at an
 * address of its own choosing: the machine provides the
 * window, it is not part of the program.  0x600000 is inside
 * the boot stub's 8 MiB identity map (the window spans
 * 0x600000..0x800000 exactly) and clear of the payload image,
 * its BSS and the stub's stack below 0x200000. */
#define RIG_WINDOW_ADDR 0x600000u
static volatile uint8_t *tdxsvc_win =
    (volatile uint8_t *)(unsigned long)RIG_WINDOW_ADDR;

static volatile struct tinycsvc_hdr *rig_hdr(void)
{
    return (volatile struct tinycsvc_hdr *)tdxsvc_win;
}

static void rig_post(volatile struct tinycsvc_desc *ring,
                     uint32_t *head, const struct tinycsvc_desc *d)
{
    volatile uint8_t *dst =
        (volatile uint8_t *)&ring[*head % TINYCSVC_RING_SLOTS];
    const uint8_t *src = (const uint8_t *)d;
    unsigned i;
    for (i = 0; i < sizeof(*d); i++)
        dst[i] = src[i];
    __asm__ volatile("" ::: "memory");
    *head = *head + 1;
}

/* images the payload registered */
#define RIG_MAX_IMAGES 4
static struct {
    char name[80];
    const uint8_t *base;
    uint64_t size;
} rig_images[RIG_MAX_IMAGES];
static unsigned rig_nimages;

unsigned tdxsvc_rig_opens;
unsigned tdxsvc_rig_closes;

void tdxsvc_rig_add_image(const char *name, const uint8_t *base,
                          uint64_t size)
{
    unsigned i;
    if (rig_nimages >= RIG_MAX_IMAGES)
        return;
    for (i = 0; name[i] && i < 79; i++)
        rig_images[rig_nimages].name[i] = name[i];
    rig_images[rig_nimages].name[i] = 0;
    rig_images[rig_nimages].base = base;
    rig_images[rig_nimages].size = size;
    rig_nimages++;
}

static int rig_open_image(void *ctx, const char *path,
                          const uint8_t **base_out,
                          uint64_t *size_out)
{
    unsigned i;
    (void)ctx;
    for (i = 0; i < rig_nimages; i++) {
        const char *a = rig_images[i].name;
        const char *b = path;
        unsigned j = 0;
        while (a[j] && a[j] == b[j])
            j++;
        if (a[j] == b[j]) {
            *base_out = rig_images[i].base;
            *size_out = rig_images[i].size;
            tdxsvc_rig_opens++;
            return 0;
        }
    }
    return -2;  /* ENOENT: the opener's own answer, as the
                   daemon's open would produce */
}

static void rig_close_image(void *ctx, const uint8_t *base,
                            uint64_t size)
{
    (void)ctx; (void)base; (void)size;
    tdxsvc_rig_closes++;
}

static void rig_barrier(void *ctx)
{
    (void)ctx;
    __asm__ volatile("" ::: "memory");
}

static uint64_t rig_fnv(const uint8_t *p, unsigned long n)
{
    uint64_t h = 1469598103934665603ull;
    unsigned long i;
    for (i = 0; i < n; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

/* the quote exchange double: records the report it was
 * handed and answers with the fixed pattern of rig.h */
unsigned tdxsvc_mock_quote_calls;
uint64_t tdxsvc_mock_quote_report_sum;

static int rig_quote_exchange(void *ctx, uint8_t *data,
                              uint32_t tdreport_len,
                              uint32_t *quote_len_out)
{
    unsigned i;
    (void)ctx;
    tdxsvc_mock_quote_calls++;
    tdxsvc_mock_quote_report_sum = rig_fnv(data, tdreport_len);
    data[0] = 'T'; data[1] = 'D'; data[2] = 'X'; data[3] = 'Q';
    data[4] = 'U'; data[5] = 'O'; data[6] = 'T'; data[7] = 'E';
    for (i = 8; i < TDXSVC_MOCK_QUOTE_LEN; i++)
        data[i] = (uint8_t)(0x71u + i);
    *quote_len_out = TDXSVC_MOCK_QUOTE_LEN;
    return 0;
}

static struct tdxcd_ops rig_ops = {
    0, rig_open_image, rig_close_image, 0, rig_barrier,
    rig_quote_exchange
};

static void rig_dispatch(struct tinycsvc_desc *d)
{
    uint64_t token = d->token;

    switch (d->op) {
    case TINYCSVC_OP_PING:
        d->status = 0;
        break;
    case TINYCSVC_OP_CONFIG:
        d->status = 0;
        d->aux = TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_FS_EXT4
               | TINYCSVC_CAP_FS_NTFS | TINYCSVC_CAP_NET;
        break;
    case TINYCSVC_OP_TDX_CREATE:
    case TINYCSVC_OP_TDX_FETCH:
    case TINYCSVC_OP_TDX_QUOTE:
    case TINYCSVC_OP_TDX_CLOSE:
        tdxcd_handle(&rig_ops, d);
        break;
    default:
        d->status = -22;  /* EINVAL */
        break;
    }
    d->token = token;
}

/* ---------------------------------------------------------- */
/* The service machine contract, doubled                       */
/* ---------------------------------------------------------- */

int tinycvirt_svc_machine_start(const void *image,
                                unsigned long image_size)
{
    volatile struct tinycsvc_hdr *h = rig_hdr();
    struct tinycsvc_desc hello;
    unsigned i;
    (void)image; (void)image_size;

    /* the header and the two rings are the parts the protocol
     * reads state from; the data area is written before it is
     * read on every crossing */
    for (i = 0; i < TINYCSVC_DATA_OFF; i++)
        tdxsvc_win[i] = 0;
    rig_ops.data = (uint8_t *)(unsigned long)
        (RIG_WINDOW_ADDR + TINYCSVC_DATA_OFF);
    h->magic = TINYCSVC_MAGIC;
    h->version = TINYCSVC_PROTO_VER;
    h->session = 0x5eed176ull;
    h->data_off = TINYCSVC_DATA_OFF;
    h->data_size = TINYCSVC_DATA_SIZE;
    h->daemon_boots = 1;

    memset(&hello, 0, sizeof hello);
    hello.op = TINYCSVC_OP_HELLO;
    hello.handle = h->session;
    hello.aux = TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_FS_EXT4
              | TINYCSVC_CAP_FS_NTFS | TINYCSVC_CAP_NET;
    rig_post((volatile struct tinycsvc_desc *)
                 (tdxsvc_win + TINYCSVC_CMP_OFF),
             (uint32_t *)&h->cmp_head, &hello);
    return 0;
}

void tinycvirt_svc_machine_stop(void)
{
}

int tinycvirt_svc_machine_alive(void)
{
    return 1;
}

int tinycvirt_svc_machine_pump(unsigned long budget_exits)
{
    volatile struct tinycsvc_hdr *h = rig_hdr();
    (void)budget_exits;
    while (h->req_tail != h->req_head) {
        struct tinycsvc_desc d;
        volatile uint8_t *src = (volatile uint8_t *)
            &((volatile struct tinycsvc_desc *)
                  (tdxsvc_win + TINYCSVC_REQ_OFF))
                [h->req_tail % TINYCSVC_RING_SLOTS];
        uint8_t *dst = (uint8_t *)&d;
        unsigned i;
        for (i = 0; i < sizeof d; i++)
            dst[i] = src[i];
        h->req_tail = h->req_tail + 1;
        rig_dispatch(&d);
        rig_post((volatile struct tinycsvc_desc *)
                     (tdxsvc_win + TINYCSVC_CMP_OFF),
                 (uint32_t *)&h->cmp_head, &d);
    }
    return 0;
}

void tinycvirt_svc_machine_doorbell(void)
{
}

volatile uint8_t *tinycvirt_svc_machine_window(void)
{
    return tdxsvc_win;
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    if (exits) *exits = 0;
    if (doorbells) *doorbells = 0;
}

/* ---------------------------------------------------------- */
/* The recording mock SEAMCALL transport                       */
/* ---------------------------------------------------------- */

struct tdxsvc_mock_call tdxsvc_mock_calls[TDXSVC_MOCK_MAX_CALLS];
unsigned tdxsvc_mock_ncalls;
uint8_t tdxsvc_mock_mrtd[48];

static uint32_t mock_fail_leaf;
static uint64_t mock_fail_status;
static int mock_absent;
static uint64_t mock_mrtd_field;
static uint64_t mock_fold;

void tdxsvc_mock_reset(void)
{
    tdxsvc_mock_ncalls = 0;
    mock_fail_leaf = 0;
    mock_fail_status = 0;
    mock_fold = 1469598103934665603ull;
    memset(tdxsvc_mock_mrtd, 0, sizeof tdxsvc_mock_mrtd);
    tdxsvc_mock_quote_calls = 0;
    tdxsvc_mock_quote_report_sum = 0;
}

void tdxsvc_mock_fail_on(uint32_t leaf, uint64_t status)
{
    mock_fail_leaf = leaf;
    mock_fail_status = status;
}

void tdxsvc_mock_set_absent(int absent)
{
    mock_absent = absent;
}

void tdxsvc_mock_set_mrtd_field(uint64_t field)
{
    mock_mrtd_field = field;
}

static void mock_fold_bytes(const uint8_t *p, unsigned long n)
{
    unsigned long i;
    for (i = 0; i < n; i++) {
        mock_fold ^= p[i];
        mock_fold *= 1099511628211ull;
    }
}

static int mock_seamcall(void *ctx, uint32_t leaf,
                         struct tinycvirt_tdx_args *args,
                         uint64_t *status)
{
    struct tdxsvc_mock_call *rec = 0;
    (void)ctx;

    if (tdxsvc_mock_ncalls < TDXSVC_MOCK_MAX_CALLS) {
        rec = &tdxsvc_mock_calls[tdxsvc_mock_ncalls];
        rec->leaf = leaf;
        rec->rcx = args->rcx;
        rec->rdx = args->rdx;
        rec->r8 = args->r8;
        rec->r9 = args->r9;
        rec->sum = 0;
    }
    tdxsvc_mock_ncalls++;

    if (mock_absent) {
        *status = TINYCVIRT_TDX_STATUS_VMFAILINVALID;
        return 0;
    }
    if (leaf == mock_fail_leaf && mock_fail_leaf != 0) {
        *status = mock_fail_status;
        mock_fail_leaf = 0;
        return 0;
    }

    *status = 0;
    switch (leaf) {
    case TINYCVIRT_TDH_SYS_INFO: {
        uint8_t *info = (uint8_t *)(unsigned long)args->rcx;
        unsigned i;
        for (i = 0; i < 1024; i++)
            info[i] = 0;
        info[0x30] = 2;         /* tdcs_base_size: 2 pages */
        info[0x31] = 0;
        break;
    }
    case TINYCVIRT_TDH_MNG_CREATE:
        mock_fold = 1469598103934665603ull;  /* a new TD */
        break;
    case TINYCVIRT_TDH_MNG_INIT: {
        /* MNG.INIT's operands: RCX is the TDR, RDX the
         * TD_PARAMS page */
        const uint8_t *params =
            (const uint8_t *)(unsigned long)args->rdx;
        if (rec)
            rec->sum = rig_fnv(params, 1024);
        mock_fold_bytes(params, 1024);
        break;
    }
    case TINYCVIRT_TDH_MEM_PAGE_ADD: {
        const uint8_t *src =
            (const uint8_t *)(unsigned long)args->r9;
        uint64_t gpa = args->rcx & ((1ull << 52) - 1);
        uint8_t gle[8];
        unsigned i;
        if (rec)
            rec->sum = rig_fnv(src, 4096);
        mock_fold_bytes(src, 4096);
        for (i = 0; i < 8; i++)
            gle[i] = (uint8_t)(gpa >> (8 * i));
        mock_fold_bytes(gle, 8);
        break;
    }
    case TINYCVIRT_TDH_MR_FINALIZE: {
        unsigned i, k;
        for (i = 0; i < 6; i++)
            for (k = 0; k < 8; k++)
                tdxsvc_mock_mrtd[i * 8 + k] =
                    (uint8_t)(mock_fold >> (8 * k));
        break;
    }
    case TINYCVIRT_TDH_MNG_RD: {
        uint64_t field = args->rdx;
        if (field >= mock_mrtd_field
            && field < mock_mrtd_field + 6) {
            unsigned idx = (unsigned)(field - mock_mrtd_field);
            uint64_t v = 0;
            unsigned k;
            for (k = 0; k < 8; k++)
                v |= (uint64_t)tdxsvc_mock_mrtd[idx * 8 + k]
                     << (8 * k);
            args->rdx = v;
            args->rcx = field + 1;
        } else {
            *status = 0x8000000000140000ull;
        }
        break;
    }
    default:
        break;
    }
    return 0;
}

void tdxsvc_rig_install_mock(void)
{
    tinycvirt_tdx_seamcall_register(mock_seamcall, 0);
}

void tdxsvc_rig_remove_mock(void)
{
    tinycvirt_tdx_seamcall_register(0, 0);
}
