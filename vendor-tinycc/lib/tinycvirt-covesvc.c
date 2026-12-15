/* tinycvirt-covesvc.c - the flat side of the CoVE assistant
 * face (tinycove.h), and the channel client core it rides on.
 *
 * A flat program drives the launch one library call at a
 * time.  Each call that needs the TVM image's pages makes
 * exactly one round trip over the service channel to the
 * service side's framework component (coved, which holds the
 * image and answers page requests; it decides nothing), and
 * each step against the TSM is issued here, through the CoVE
 * operation layer (tinycvirt-cove.h), in the same order the
 * operation layer's direct-drive sequence uses - this unit
 * is that sequence cut at the call boundaries the program
 * asked for, not a second launch implementation.
 *
 * Session state lives here, keyed by the session id the
 * program holds: the operation layer's TVM and vCPU objects
 * and the counts the status call reports.  The service
 * side holds only the image and a fetch cursor.  No policy
 * lives in either: the load contract arrives inside the
 * image, and when to stop is the program's sequence of
 * calls.
 *
 * The channel client core below is the service channel's
 * own discipline - one serialized intent in flight, tokens
 * matched against completions, the daemon's HELLO consumed
 * by the handshake bookkeeping, a not-READY service answered
 * ENOTCONN at once, a session lost under a call answered
 * ECONNRESET - in the shape the service stack's client
 * (tinycvirt-svc.c) defines it.  This build carries no file
 * or socket surface for the core to serve, so the core
 * lives here with its only rider; at integration it is the
 * stack's client again and this unit calls its
 * tinycvirt_svc_call_raw, as the SEV face does.
 *
 * The bring-up (tinycvirt_svc_enable) is the framework's
 * service switch itself, in the shape tinycvirt-svc.h
 * declares it: it starts the riscv64 service machine (on
 * the combined service image when one is handed over, on
 * the boot handoff's service when none is) and drives the
 * handshake - HELLO, then CONFIG - to READY.
 */
#include "tinycove.h"
#include "tinycvirt.h"
#include "tinycvirt-cove.h"
#include "tinycvirt-svc.h"
#include "tinycsvc-proto.h"
#include "tinycvirt-svc-int.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


/* The channel's error vocabulary is the negative errno
 * values tinycove.h names.  The flat world carries no
 * <errno.h>; the numbers are the Linux ABI's, fixed by the
 * channel contract (the component's core spells its own the
 * same way), so they are stated here rather than included. */
#ifndef ENOTCONN
#define ENOTCONN    107
#endif
#ifndef ECONNRESET
#define ECONNRESET  104
#endif
#ifndef EIO
#define EIO         5
#endif
#ifndef ENAMETOOLONG
#define ENAMETOOLONG 36
#endif

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* ---------------------------------------------------------- */
/* Small utilities                                             */
/* ---------------------------------------------------------- */

static void memzero(void *p, unsigned long n)
{
    volatile uint8_t *b = (volatile uint8_t *)p;
    unsigned long i;
    for (i = 0; i < n; i++)
        b[i] = 0;
}

#define COVE_BARRIER() __asm__ volatile("fence" ::: "memory")

/* ---------------------------------------------------------- */
/* The channel client core                                     */
/* ---------------------------------------------------------- */

static tinycplat_stdio_svc_state_t svc_state_var = TINYCPLAT_STDIO_SVC_CLOSED;
static uint64_t svc_caps;       /* the daemon's capability bits,
                                   from the CONFIG completion */
static int      svc_machine_up;
static uint64_t svc_session;    /* current daemon session, 0 = none */
static int      svc_lost;       /* the daemon life under us changed */
static uint64_t svc_token = 1;
static uint64_t svc_n_requests;

static volatile struct tinycsvc_hdr *svc_hdr(void)
{
    return (volatile struct tinycsvc_hdr *)
        tinycvirt_svc_machine_window();
}

static volatile struct tinycsvc_desc *svc_req_ring(void)
{
    return (volatile struct tinycsvc_desc *)
        (tinycvirt_svc_machine_window() + TINYCSVC_REQ_OFF);
}

static volatile struct tinycsvc_desc *svc_cmp_ring(void)
{
    return (volatile struct tinycsvc_desc *)
        (tinycvirt_svc_machine_window() + TINYCSVC_CMP_OFF);
}

static volatile uint8_t *svc_data(void)
{
    return tinycvirt_svc_machine_window() + TINYCSVC_DATA_OFF;
}

static void svc_desc_out(struct tinycsvc_desc *dst,
                         volatile struct tinycsvc_desc *src)
{
    unsigned i;
    uint8_t *d = (uint8_t *)dst;
    volatile uint8_t *s = (volatile uint8_t *)src;
    for (i = 0; i < sizeof(*dst); i++)
        d[i] = s[i];
}

static void svc_desc_in(volatile struct tinycsvc_desc *dst,
                        const struct tinycsvc_desc *src)
{
    unsigned i;
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (i = 0; i < sizeof(*dst); i++)
        d[i] = s[i];
}

static void svc_data_read(uint8_t *dst, uint32_t off, uint32_t n)
{
    volatile uint8_t *s = svc_data() + off;
    uint32_t i;
    for (i = 0; i < n; i++)
        dst[i] = s[i];
}

static void svc_data_write(uint32_t off, const uint8_t *src,
                           uint32_t n)
{
    volatile uint8_t *d = svc_data() + off;
    uint32_t i;
    for (i = 0; i < n; i++)
        d[i] = src[i];
    COVE_BARRIER();
}

/* Collect one completion if the ring holds one.  Returns 1
 * and fills *out (and *is_hello) when it did.  HELLO is
 * consumed here, never handed to a caller: it advances the
 * handshake bookkeeping instead. */
static int svc_take_completion(struct tinycsvc_desc *out,
                               int *is_hello)
{
    volatile struct tinycsvc_hdr *h = svc_hdr();
    struct tinycsvc_desc d;
    *is_hello = 0;
    if (h->cmp_tail == h->cmp_head)
        return 0;
    svc_desc_out(&d, &svc_cmp_ring()[h->cmp_tail % TINYCSVC_RING_SLOTS]);
    h->cmp_tail = h->cmp_tail + 1;
    if (d.op == TINYCSVC_OP_HELLO) {
        *is_hello = 1;
        if (svc_session != 0 && d.handle != svc_session)
            svc_lost = 1;   /* a new daemon life under an old
                               state: in-flight waiters see the
                               drop as ECONNRESET */
        svc_session = d.handle;
        return 1;
    }
    *out = d;
    return 1;
}

/* Submit one intent and pump the machine until its
 * completion lands.  Returns 0 with *out filled, or
 * -ECONNRESET when the session was lost under the
 * request, or when the machine's pump reported the
 * peer gone.  No slice count ends the wait - the
 * slice below only sizes one pump call - so a live
 * peer is waited on for as long as its answer takes
 * and a gone peer is the pump's report to make: the
 * same three exits as the service stack's own client
 * (tinycvirt-svc.c). */
#define SVC_PUMP_SLICE  200000ul   /* exits per pump slice */

static int svc_call(struct tinycsvc_desc *req,
                    struct tinycsvc_desc *out)
{
    volatile struct tinycsvc_hdr *h = svc_hdr();
    uint64_t token = svc_token++;

    req->token = token;
    svc_desc_in(&svc_req_ring()[h->req_head % TINYCSVC_RING_SLOTS],
                req);
    COVE_BARRIER();
    h->req_head = h->req_head + 1;
    svc_n_requests++;
    tinycvirt_svc_machine_doorbell();

    for (;;) {
        struct tinycsvc_desc d;
        int is_hello;
        /* drain first: the completion may already sit there */
        while (svc_take_completion(&d, &is_hello)) {
            if (is_hello) {
                if (svc_lost)
                    return -ECONNRESET;  /* lost under us */
                continue;
            }
            if (d.token == token) {
                *out = d;
                return 0;
            }
            /* a completion for nobody: the serialized client
             * never has two in flight, so this is stale */
        }
        if (tinycvirt_svc_machine_pump(SVC_PUMP_SLICE) < 0) {
            svc_state_var = TINYCPLAT_STDIO_SVC_CLOSED;
            return -ECONNRESET;
        }
    }
}

/* One serialized intent round trip under the readiness gate:
 * 0 with *cmp filled, -ENOTCONN when the service is not
 * READY, -ECONNRESET when the session was lost under the
 * request, or the completion's negative-errno status. */
static int svc_call_raw(struct tinycsvc_desc *req,
                        struct tinycsvc_desc *cmp)
{
    if (svc_state_var != TINYCPLAT_STDIO_SVC_READY)
        return -ENOTCONN;
    if (svc_call(req, cmp) != 0)
        return -ECONNRESET;
    if (cmp->status < 0)
        return (int)cmp->status;
    return 0;
}

/* ---------------------------------------------------------- */
/* Bring-up                                                    */
/* ---------------------------------------------------------- */

static uint32_t svc_ipv4(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    /* the wire carries IPv4 fields in network byte order */
    return (uint32_t)a | ((uint32_t)b << 8)
         | ((uint32_t)c << 16) | ((uint32_t)d << 24);
}

int tinycvirt_svc_enable(const struct tinycvirt_svc_options *opts)
{
    const struct tinycvirt_svc_image_hdr *hdr;
    struct tinycsvc_desc req, cmp;
    struct tinycsvc_net_config cfg;
    int rc;

    if (opts && !opts->enable)
        return 0;                    /* the switch stays off */
    if (svc_state_var == TINYCPLAT_STDIO_SVC_READY)
        return 0;
    if (opts && opts->image) {
        /* an image was selected: it must be a whole combined
         * service image before anything is started on it.
         * No image selected (the options' NULL, or no
         * options at all) leaves the choice to the machine:
         * the boot handoff's service, which is the peer
         * seat's form - the boot chain has already placed
         * and started the service, and the machine claims
         * the seat's channel instead of an image. */
        hdr = opts->image;
        if (opts->image_size < sizeof(*hdr))
            return TINYCVIRT_SVC_E_BADIMAGE;
        if (hdr->magic != TINYCVIRT_SVC_IMAGE_MAGIC
            || hdr->version != TINYCVIRT_SVC_IMAGE_VERSION
            || hdr->kernel_off + hdr->kernel_size
               > opts->image_size
            || hdr->initrd_off + hdr->initrd_size
               > opts->image_size
            || hdr->dtb_off + hdr->dtb_size > opts->image_size
            || hdr->kernel_size == 0 || hdr->dtb_size == 0)
            return TINYCVIRT_SVC_E_BADIMAGE;
    }

    rc = tinycvirt_svc_machine_start(opts ? opts->image : 0,
                                     opts ? opts->image_size : 0);
    if (rc)
        return rc;
    svc_machine_up = 1;
    svc_state_var = TINYCPLAT_STDIO_SVC_STARTING;
    svc_session = 0;
    svc_lost = 0;

    /* wait for the daemon's HELLO: the wait ends on the
     * HELLO itself or on the pump's report that the peer
     * is gone, with no slice count expiring it first -
     * the daemon boots at its own pace on the far side */
    for (;;) {
        struct tinycsvc_desc d;
        int is_hello;
        while (svc_take_completion(&d, &is_hello))
            if (is_hello)
                goto hello_in;
        if (tinycvirt_svc_machine_pump(SVC_PUMP_SLICE) < 0) {
            svc_state_var = TINYCPLAT_STDIO_SVC_CLOSED;
            return -ECONNRESET;
        }
    }

hello_in:
    /* HELLO is in: send CONFIG with the network identity
     * the options carry (the switch's documented defaults
     * wherever a field is zero); the completion's aux
     * carries the daemon's capability bits, kept for
     * tinycvirt_svc_capabilities(). */
    memzero(&cfg, sizeof cfg);
    cfg.ip = (opts && opts->ip) ? opts->ip
                                : svc_ipv4(10, 0, 2, 15);
    cfg.netmask = (opts && opts->netmask) ? opts->netmask
                                : svc_ipv4(255, 255, 255, 0);
    cfg.gateway = (opts && opts->gateway) ? opts->gateway
                                : svc_ipv4(10, 0, 2, 2);
    cfg.dns_ip = (opts && opts->dns_ip) ? opts->dns_ip
                                : svc_ipv4(10, 0, 2, 3);
    cfg.dns_port = (opts && opts->dns_port)
        ? (uint16_t)((opts->dns_port << 8) | (opts->dns_port >> 8))
        : (uint16_t)((53u << 8) | (53u >> 8));
    svc_data_write(0, (const uint8_t *)&cfg, sizeof cfg);

    memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_CONFIG;
    rc = svc_call(&req, &cmp);
    if (rc) {
        svc_state_var = TINYCPLAT_STDIO_SVC_CLOSED;
        return rc;
    }
    if (cmp.status < 0) {
        svc_state_var = TINYCPLAT_STDIO_SVC_CLOSED;
        return (int)cmp.status;
    }
    svc_caps = cmp.aux;
    svc_state_var = TINYCPLAT_STDIO_SVC_READY;
    return 0;
}

int tinycvirt_svc_disable(void)
{
    if (svc_machine_up) {
        tinycvirt_svc_machine_stop();
        svc_machine_up = 0;
    }
    svc_state_var = TINYCPLAT_STDIO_SVC_CLOSED;
    svc_session = 0;
    svc_caps = 0;
    return 0;
}

tinycplat_stdio_svc_state_t tinycvirt_svc_state(void)
{
    return svc_state_var;
}

uint32_t tinycvirt_svc_capabilities(void)
{
    return svc_state_var == TINYCPLAT_STDIO_SVC_READY
        ? (uint32_t)svc_caps : 0;
}

void tinycvirt_svc_stats(struct tinycvirt_svc_stats *out)
{
    uint64_t exits = 0, doorbells = 0;

    if (!out)
        return;
    tinycvirt_svc_machine_stats(&exits, &doorbells);
    out->exits = exits;
    out->requests = svc_n_requests;
    out->restarts = 0;   /* this build's machine never
                            restarts the service under a live
                            session: a daemon life change
                            surfaces as a lost session
                            instead */
    out->doorbells = doorbells;
}

/* ---------------------------------------------------------- */
/* Sessions                                                    */
/* ---------------------------------------------------------- */

#define COVESVC_MAX_SESSIONS 4

struct covesvc_session {
    int      used;
    int      voided;        /* an execution step failed in a
                               way that leaves the launch
                               unusable: only destroy remains
                               valid */
    int      tvm_created;   /* the operation layer holds a TVM */
    int      vcpu_created;
    int      load_begun;    /* the measured load's region is
                               declared at the TSM */
    int      svc_open;      /* the component holds the image  */
    uint32_t stage;         /* enum tinycove_stage (0 = none) */
    uint64_t svc_handle;
    uint32_t total_pages;
    uint32_t pages_fed;
    int      last_error;
    int      has_diag;
    struct tinycvirt_cove_diag diag;
    struct tinycove_image_hdr hdr;  /* the load contract */
    const struct tinycvirt_cove_alloc *alloc;
    struct tinycvirt_cove_tvm tvm;
    struct tinycvirt_cove_vcpu vcpu;
};

static struct covesvc_session covesvc_sessions[COVESVC_MAX_SESSIONS];

/* one fetched batch's header, read out of the data area page
 * by page (the batch itself never needs a second home) */
static struct {
    uint32_t count;
    uint32_t reserved;
    struct tinycove_page_desc pages[TINYCOVE_BATCH_MAX];
} covesvc_batch_hdr;

static struct covesvc_session *covesvc_find(uint32_t id)
{
    if (id == 0 || id > COVESVC_MAX_SESSIONS)
        return 0;
    if (!covesvc_sessions[id - 1].used)
        return 0;
    return &covesvc_sessions[id - 1];
}

/* Release everything a session holds, in an order that works
 * at any stage.  Every step is attempted; the first failure
 * is returned.  The slot is freed either way. */
static int covesvc_teardown(struct covesvc_session *s)
{
    int first = 0, rc;

    if (s->tvm_created) {
        struct tinycvirt_cove_diag d;
        rc = tinycvirt_cove_tvm_destroy(&s->tvm, &d);
        if (rc && !first)
            first = rc;
        s->tvm_created = 0;
        s->vcpu_created = 0;
    }
    if (s->svc_open) {
        struct tinycsvc_desc req, cmp;
        memzero(&req, sizeof req);
        req.op = TINYCSVC_OP_COVE_CLOSE;
        req.handle = s->svc_handle;
        rc = svc_call_raw(&req, &cmp);
        if (rc && !first)
            first = rc;
        s->svc_open = 0;
    }
    s->used = 0;
    s->stage = 0;
    return first;
}

static int covesvc_fail(struct covesvc_session *s, int rc)
{
    s->last_error = rc;
    covesvc_teardown(s);
    return rc;
}

/* ---------------------------------------------------------- */
/* The face                                                    */
/* ---------------------------------------------------------- */

int tinycove_create(const struct tinycove_params *params,
                    uint32_t *id_out)
{
    struct covesvc_session *s = 0;
    struct tinycsvc_desc req, cmp;
    struct tinycvirt_cove_tsm_info info;
    unsigned long region_pages, pt_pages;
    unsigned i;
    int rc;

    if (!params || !params->image || !params->alloc
        || !params->alloc->alloc_pages || !id_out)
        return TINYCVIRT_E_INVAL;
    for (i = 0; params->image[i]; i++)
        if (i >= 79)
            return -ENAMETOOLONG;

    /* the TSM refusal is never masked by anything below: a
     * machine whose TSM is absent or not Ready cannot run
     * CoVE at all, whether or not the image happens to open */
    if (!tinycvirt_cove_probe())
        return TINYCVIRT_E_NODEV;
    {
        struct tinycvirt_cove_diag d;
        if (tinycvirt_cove_tsm_info(&info, &d) != TINYCVIRT_OK)
            return TINYCVIRT_E_NODEV;
    }

    for (i = 0; i < COVESVC_MAX_SESSIONS; i++)
        if (!covesvc_sessions[i].used) {
            s = &covesvc_sessions[i];
            break;
        }
    if (!s)
        return TINYCVIRT_E_NOMEM;
    memzero(s, sizeof *s);
    s->used = 1;
    s->alloc = params->alloc;

    /* the image first: an image the service side cannot open
     * fails the create before any TSM state exists */
    memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_COVE_CREATE;
    for (i = 0; params->image[i]; i++)
        req.path[i] = params->image[i];
    req.path[i] = 0;
    rc = svc_call_raw(&req, &cmp);
    if (rc)
        return covesvc_fail(s, rc);
    s->svc_open = 1;
    s->svc_handle = cmp.handle;
    s->total_pages = (uint32_t)cmp.aux;
    if (cmp.length < sizeof(s->hdr) || s->total_pages == 0)
        return covesvc_fail(s, -EIO);
    svc_data_read((uint8_t *)&s->hdr, 0, sizeof s->hdr);
    if (s->hdr.magic != TINYCOVE_IMAGE_MAGIC || s->hdr.version != 1
        || ((s->hdr.file_len + TINYCVIRT_COVE_PAGE - 1)
            / TINYCVIRT_COVE_PAGE) != s->total_pages
        || s->hdr.footprint_len < s->hdr.file_len)
        return covesvc_fail(s, -EIO);

    rc = tinycvirt_cove_tvm_create(&s->tvm, s->alloc, &s->diag);
    if (rc) {
        s->has_diag = 1;
        return covesvc_fail(s, rc);
    }
    s->tvm_created = 1;

    rc = tinycvirt_cove_tvm_attach_shmem(&s->tvm, s->alloc,
                                         &s->diag);
    if (rc) {
        s->has_diag = 1;
        return covesvc_fail(s, rc);
    }

    /* page tables for the declared region: an internal
     * mechanism quantity, sized from the region the image
     * itself declares - enough second-level tables to cover
     * it, with the root and the TSM's own needs in the base
     * allowance */
    region_pages = s->hdr.region_pages;
    if (!region_pages)
        region_pages = (s->hdr.footprint_len
                        + TINYCVIRT_COVE_PAGE - 1)
                       / TINYCVIRT_COVE_PAGE;
    pt_pages = 12 + (region_pages >> 6);
    rc = tinycvirt_cove_tvm_add_pt_pages(&s->tvm, s->alloc,
                                         pt_pages, &s->diag);
    if (rc) {
        s->has_diag = 1;
        return covesvc_fail(s, rc);
    }

    /* the vCPU exists from the start, as the operation
     * layer's own sequence creates it: the borrowed vCPU is
     * how the payload drives the guest once the session is
     * initialized, so it is ready long before that */
    rc = tinycvirt_cove_vcpu_create(&s->tvm, &s->vcpu, s->alloc,
                                    0, &s->diag);
    if (rc) {
        s->has_diag = 1;
        return covesvc_fail(s, rc);
    }
    s->vcpu_created = 1;

    s->stage = TINYCOVE_STAGE_FEEDING;
    *id_out = (uint32_t)(s - covesvc_sessions) + 1;
    return 0;
}

int tinycove_load(uint32_t id, uint32_t max_pages,
                  uint32_t *loaded_out)
{
    struct covesvc_session *s = covesvc_find(id);
    struct tinycsvc_desc req, cmp;
    uint32_t want, i;
    int rc;

    if (!s || !loaded_out)
        return TINYCVIRT_E_INVAL;
    if (s->voided || s->stage != TINYCOVE_STAGE_FEEDING)
        return TINYCVIRT_E_STATE;
    if (max_pages == 0)
        return TINYCVIRT_E_INVAL;
    *loaded_out = 0;
    if (s->pages_fed >= s->total_pages)
        return 0;   /* the sequence is complete; nothing owed */

    want = s->total_pages - s->pages_fed;
    if (want > max_pages)
        want = max_pages;
    if (want > TINYCOVE_BATCH_MAX)
        want = TINYCOVE_BATCH_MAX;

    memzero(&req, sizeof req);
    req.op = TINYCSVC_OP_COVE_FETCH;
    req.handle = s->svc_handle;
    req.aux = want;
    rc = svc_call_raw(&req, &cmp);
    if (rc) {
        s->last_error = rc;
        return rc;
    }
    if (cmp.length < TINYCOVE_BATCH_DATA_OFF) {
        s->last_error = -EIO;
        return -EIO;  /* the component answered
                                   nothing usable while pages
                                   are owed */
    }
    svc_data_read((uint8_t *)&covesvc_batch_hdr, 0,
                  sizeof covesvc_batch_hdr);
    if (covesvc_batch_hdr.count == 0
        || covesvc_batch_hdr.count > want
        || cmp.length < TINYCOVE_BATCH_DATA_OFF
            + (uint64_t)covesvc_batch_hdr.count
              * TINYCVIRT_COVE_PAGE) {
        s->last_error = -EIO;
        return -EIO;
    }

    for (i = 0; i < covesvc_batch_hdr.count; i++) {
        const struct tinycove_page_desc *pd =
            &covesvc_batch_hdr.pages[i];
        uint32_t idx = s->pages_fed + i;

        /* the component's walk is the file's pages in order;
         * a descriptor that names anything else is the
         * component answering off its contract */
        if (pd->type != TINYCOVE_PAGE_MEASURED
            || pd->gpa != s->hdr.guest_base
               + (uint64_t)idx * TINYCVIRT_COVE_PAGE) {
            s->last_error = -EIO;
            return -EIO;
        }
    }

    /* the batch is measured into the TVM straight out of
     * the window: the first batch declares the region at
     * the TSM, every batch is then fed at the guest address
     * the walk has reached.  A TSM step that fails leaves a
     * half-fed image no launch can continue from: the
     * session is void, destroy stays valid. */
    if (!s->load_begun) {
        struct tinycvirt_cove_load_options load;

        memzero(&load, sizeof load);
        load.file_len = s->hdr.file_len;
        load.footprint_len = s->hdr.footprint_len;
        load.guest_base = s->hdr.guest_base;
        load.region_pages = s->hdr.region_pages;
        load.entry = s->hdr.entry;
        load.entry_arg = s->hdr.entry_arg;
        rc = tinycvirt_cove_tvm_begin_load(&s->tvm, &load,
                                           &s->diag);
        if (rc) {
            s->has_diag = 1;
            s->last_error = rc;
            s->voided = 1;
            return rc;
        }
        s->load_begun = 1;
    }
    rc = tinycvirt_cove_tvm_feed(&s->tvm, s->alloc,
                                 (const void *)(svc_data()
                                     + TINYCOVE_BATCH_DATA_OFF),
                                 (unsigned long)
                                     covesvc_batch_hdr.count
                                     * TINYCVIRT_COVE_PAGE,
                                 &s->diag);
    if (rc) {
        s->has_diag = 1;
        s->last_error = rc;
        s->voided = 1;
        return rc;
    }
    s->pages_fed += covesvc_batch_hdr.count;
    *loaded_out = covesvc_batch_hdr.count;
    return 0;
}

int tinycove_init(uint32_t id)
{
    struct covesvc_session *s = covesvc_find(id);
    int rc;

    if (!s)
        return TINYCVIRT_E_INVAL;
    if (s->voided || s->stage != TINYCOVE_STAGE_FEEDING)
        return TINYCVIRT_E_STATE;
    if (s->pages_fed < s->total_pages)
        return TINYCVIRT_E_STATE;   /* pages still owed */

    rc = tinycvirt_cove_tvm_finalize(&s->tvm, &s->diag);
    if (rc) {
        s->has_diag = 1;
        s->last_error = rc;
        s->voided = 1;
        return rc;
    }
    s->stage = TINYCOVE_STAGE_LAUNCHED;
    return 0;
}

int tinycove_status(uint32_t id, struct tinycove_status *st)
{
    struct covesvc_session *s = covesvc_find(id);

    if (!s || !st)
        return TINYCVIRT_E_INVAL;
    memzero(st, sizeof *st);
    st->stage = s->stage;
    st->pages_fed = s->pages_fed;
    st->total_pages = s->total_pages;
    st->last_error = s->last_error;
    if (s->vcpu_created) {
        st->exits = s->vcpu.exits;
        st->zero_pages_filled = s->vcpu.zero_pages_filled;
        st->shared_pages_backed = s->vcpu.shared_pages_backed;
    }
    return 0;
}

int tinycove_last_diag(uint32_t id,
                       struct tinycvirt_cove_diag *diag)
{
    struct covesvc_session *s = covesvc_find(id);

    if (!s || !diag)
        return TINYCVIRT_E_INVAL;
    if (!s->has_diag)
        return TINYCVIRT_E_INVAL;
    *diag = s->diag;
    return 0;
}

int tinycove_destroy(uint32_t id)
{
    struct covesvc_session *s = covesvc_find(id);

    if (!s)
        return TINYCVIRT_E_INVAL;
    return covesvc_teardown(s);
}

struct tinycvirt_cove_tvm *tinycove_tvm(uint32_t id)
{
    struct covesvc_session *s = covesvc_find(id);

    if (!s || !s->tvm_created)
        return 0;
    return &s->tvm;
}

struct tinycvirt_cove_vcpu *tinycove_vcpu(uint32_t id)
{
    struct covesvc_session *s = covesvc_find(id);

    if (!s || !s->vcpu_created)
        return 0;
    return &s->vcpu;
}
