/* tdxsvc.c - the tdxsvc acceptance payload: a flat program
 * that drives the TDX assistant face (tinyctdx.h) through its
 * whole lifecycle against the rig's doubles (rig.c), and
 * asserts each step against independently computed values.
 *
 * The program is written the way a program using this face is
 * written: enable the service, create a session on a named TD
 * image, load it in batches, init and pin the returned
 * measurement against the value the image's own contents
 * imply, exchange a report for a quote, destroy.  The failure
 * phases use the same calls.
 *
 * The doubles are a service machine with the shipped tdxcd
 * core behind it and a recording mock module; neither a TDX
 * module nor a service VM exists in this environment.  What
 * is asserted here is the protocol, the SEAMCALL sequence and
 * the bookkeeping - see the round's CHECK for the evidence
 * grade.
 */
#include "tinycplat.h"
#include "tinyctdx.h"
#include "tinycvirt.h"
#include "tinycvirt-plat.h"
#include "tinycvirt-tdx.h"
#include "tinycvirt-svc.h"
#include "tinycsvc-proto.h"
#include "rig.h"

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);
extern int memcmp(const void *a, const void *b, unsigned long n);

static int fails;
#define CHECK(cond, n) do { \
    if (!(cond)) { \
        tinycplat_puts("TDXSVC-FAIL " #n "\n"); \
        fails++; \
        return (n); \
    } \
} while (0)

/* ---------------------------------------------------------- */
/* The TD image the program names                              */
/* ---------------------------------------------------------- */

#define IMG_KERNEL_LEN 9000u    /* 3 layout pages */
#define IMG_RAMFS_LEN  5000u    /* 2 layout pages */
#define IMG_PARAMS_OFF 4096u
#define IMG_KERNEL_OFF 8192u
#define IMG_RAMFS_OFF  (8192u + 12288u)
#define IMG_SIZE       (IMG_RAMFS_OFF + 8192u)
#define IMG_PAGES      5u
#define IMG_HKID       0x2Au
/* the MRTD field identifier this image states in its params
 * page (a caller-ABI datum, like the TD_PARAMS CPUID values) */
#define IMG_MRTD_FIELD TINYCVIRT_TDX_FIELD_ID(17, 0x100)

static uint8_t img_buf[IMG_SIZE] __attribute__((aligned(4096)));

static void build_image(void)
{
    struct tinyctdx_image_hdr *h =
        (struct tinyctdx_image_hdr *)img_buf;
    struct tinyctdx_params_page *pp =
        (struct tinyctdx_params_page *)(img_buf + IMG_PARAMS_OFF);
    struct tinycvirt_tdx_params *tp =
        (struct tinycvirt_tdx_params *)(void *)pp->td_params;
    unsigned i;

    memset(img_buf, 0, sizeof img_buf);
    /* the params page's own byte pattern first, so the page
     * the module is handed is fully determined; the stated
     * fields are then written over it (the container header
     * has page 0 to itself, as the SEV container's does) */
    for (i = 0; i < 4096; i++)
        img_buf[IMG_PARAMS_OFF + i] = (uint8_t)(i * 5u + 1u);
    for (i = 0; i < IMG_KERNEL_LEN; i++)
        img_buf[IMG_KERNEL_OFF + i] = (uint8_t)(i * 7u + 3u);
    for (i = 0; i < IMG_RAMFS_LEN; i++)
        img_buf[IMG_RAMFS_OFF + i] = (uint8_t)(i * 13u + 0x40u);

    memset(tp, 0, sizeof *tp);
    tp->attributes = 0;
    tp->xfam = 0x3u;            /* FP + SSE */
    tp->max_vcpus = 1;
    tp->eptp_controls = 0x3u;   /* 4-level EPT, WB */
    tp->exec_controls = 0x1u;   /* enable EPT */
    tp->tsc_frequency = 100u;

    pp->vp_init_rcx = 0;
    pp->vp_x2apic_id = 0;
    pp->nr_vp_pages = 2;
    pp->mrtd_field = IMG_MRTD_FIELD;

    h->magic = TINYCTDX_IMAGE_MAGIC;
    h->version = 1;
    h->params_off = IMG_PARAMS_OFF;
    h->kernel_off = IMG_KERNEL_OFF;
    h->kernel_len = IMG_KERNEL_LEN;
    h->ramfs_off = IMG_RAMFS_OFF;
    h->ramfs_len = IMG_RAMFS_LEN;
    h->mem_size = 256ull * 1024 * 1024;
    h->base_gpa = 0;
}

/* a stand-in service image for the client's enable: header
 * only - the rig's machine double does not read the rest */
static uint8_t svc_img[4096] __attribute__((aligned(4096)));

static void build_svc_image(void)
{
    struct tinycvirt_svc_image_hdr *h =
        (struct tinycvirt_svc_image_hdr *)svc_img;
    memset(svc_img, 0, sizeof svc_img);
    h->magic = TINYCVIRT_SVC_IMAGE_MAGIC;
    h->version = TINYCVIRT_SVC_IMAGE_VERSION;
    h->kernel_off = 4096;
    h->kernel_size = 0;
    h->initrd_off = 4096;
    h->initrd_size = 0;
    h->dtb_off = 4096;
    h->dtb_size = 0;
}

/* ---------------------------------------------------------- */
/* The expected values, computed independently                 */
/* ---------------------------------------------------------- */

static uint64_t fnv(const uint8_t *p, unsigned long n)
{
    uint64_t h = 1469598103934665603ull;
    unsigned long i;
    for (i = 0; i < n; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

/* layout page index composed from the image the way the
 * container walk composes it: kernel pages, then ramfs
 * pages, tails zero-padded */
static void expected_page(unsigned index, uint8_t out[4096])
{
    unsigned i;
    for (i = 0; i < 4096; i++)
        out[i] = 0;
    if (index < 3) {
        unsigned off = index * 4096;
        unsigned n = IMG_KERNEL_LEN - off;
        if (n > 4096) n = 4096;
        memcpy(out, img_buf + IMG_KERNEL_OFF + off, n);
    } else {
        unsigned off = (index - 3) * 4096;
        unsigned n = IMG_RAMFS_LEN - off;
        if (n > 4096) n = 4096;
        memcpy(out, img_buf + IMG_RAMFS_OFF + off, n);
    }
}

/* the mock module's MRTD fold (rig.h), recomputed from the
 * image: FNV-1a over the TD_PARAMS, then per page its bytes
 * and its GPA */
static void expected_mrtd(uint8_t out[48])
{
    uint64_t h = 1469598103934665603ull;
    uint8_t page[4096];
    unsigned idx, i, k;

    for (i = 0; i < 1024; i++) {
        h ^= img_buf[IMG_PARAMS_OFF + i];
        h *= 1099511628211ull;
    }
    for (idx = 0; idx < IMG_PAGES; idx++) {
        uint64_t gpa = (uint64_t)idx * 4096;
        expected_page(idx, page);
        for (i = 0; i < 4096; i++) {
            h ^= page[i];
            h *= 1099511628211ull;
        }
        for (k = 0; k < 8; k++) {
            h ^= (uint8_t)(gpa >> (8 * k));
            h *= 1099511628211ull;
        }
    }
    for (i = 0; i < 6; i++)
        for (k = 0; k < 8; k++)
            out[i * 8 + k] = (uint8_t)(h >> (8 * k));
}

/* the expected leaf sequence of one full lifecycle, built
 * from the leaf constants */
#define EXP_MAX 160
static uint32_t exp_seq[EXP_MAX];
static unsigned exp_n;

static void exp_push(uint32_t leaf)
{
    if (exp_n < EXP_MAX)
        exp_seq[exp_n] = leaf;
    exp_n++;
}

static void exp_extends(void)
{
    unsigned i;
    for (i = 0; i < 16; i++)
        exp_push(TINYCVIRT_TDH_MR_EXTEND);
}

static void build_expected_sequence(void)
{
    unsigned i;
    exp_n = 0;
    /* create: the face's own probe, then the TD build, init
     * and vCPU bring-up (the creation gate issues no call of
     * its own when a transport is registered - the
     * registration is the presence declaration it accepts) */
    exp_push(TINYCVIRT_TDH_SYS_INFO);
    exp_push(TINYCVIRT_TDH_MNG_CREATE);
    exp_push(TINYCVIRT_TDH_MNG_ADDCX);
    exp_push(TINYCVIRT_TDH_MNG_ADDCX);
    exp_push(TINYCVIRT_TDH_MNG_KEY_CONFIG);
    exp_push(TINYCVIRT_TDH_MNG_INIT);
    exp_push(TINYCVIRT_TDH_VP_CREATE);
    exp_push(TINYCVIRT_TDH_VP_ADDCX);
    exp_push(TINYCVIRT_TDH_VP_ADDCX);
    exp_push(TINYCVIRT_TDH_VP_INIT);
    /* load batch 1 (pages 0,1): SEPT pages ahead of page 0 */
    exp_push(TINYCVIRT_TDH_MEM_SEPT_ADD);
    exp_push(TINYCVIRT_TDH_MEM_SEPT_ADD);
    exp_push(TINYCVIRT_TDH_MEM_PAGE_ADD);
    exp_extends();
    exp_push(TINYCVIRT_TDH_MEM_PAGE_ADD);
    exp_extends();
    /* load batch 2 (pages 2,3,4) */
    for (i = 0; i < 3; i++) {
        exp_push(TINYCVIRT_TDH_MEM_PAGE_ADD);
        exp_extends();
    }
    /* init: finalize, MRTD readback */
    exp_push(TINYCVIRT_TDH_MR_FINALIZE);
    for (i = 0; i < 6; i++)
        exp_push(TINYCVIRT_TDH_MNG_RD);
    /* destroy: flush, track, reclaim the tracked pages,
     * free the key id, reclaim the TDR - the TD face's
     * documented teardown order */
    exp_push(TINYCVIRT_TDH_VP_FLUSH);
    exp_push(TINYCVIRT_TDH_MNG_VPFLUSHDONE);
    exp_push(TINYCVIRT_TDH_MEM_TRACK);
    for (i = 0; i < 12; i++)
        exp_push(TINYCVIRT_TDH_PHYMEM_PAGE_RECLAIM);
    exp_push(TINYCVIRT_TDH_MNG_KEY_RECLAIMID);
    exp_push(TINYCVIRT_TDH_PHYMEM_PAGE_RECLAIM);
}

/* ---------------------------------------------------------- */

int main(void)
{
    struct tinycvirt_plat_info info;
    struct tinycvirt_svc_options opts;
    struct tinyctdx_params params;
    struct tinyctdx_status st;
    struct tinyctdx_report rep;
    uint8_t expected_meas[TINYCTDX_MEASUREMENT_SIZE];
    uint8_t meas[TINYCTDX_MEASUREMENT_SIZE];
    uint8_t page[4096];
    uint8_t quote[512];
    uint32_t id = 0, n = 0, qlen;
    unsigned i, add_idx;
    int rc;

    build_image();
    build_svc_image();
    build_expected_sequence();
    expected_mrtd(expected_meas);
    tdxsvc_rig_add_image("guest.ttdx", img_buf, IMG_SIZE);

    memset(&opts, 0, sizeof opts);
    opts.enable = 1;
    opts.image = svc_img;
    opts.image_size = sizeof svc_img;
    rc = tinycvirt_svc_enable(&opts);
    CHECK(rc == 0, 1);

    tdxsvc_rig_install_mock();
    tdxsvc_mock_reset();
    tdxsvc_mock_set_absent(0);
    tdxsvc_mock_set_mrtd_field(IMG_MRTD_FIELD);

    /* the rig's CPU model is an Intel one: the vendor gate
     * the face applies first must pass on it (the refusal
     * itself is asserted on an AMD model by the TDX face's
     * own suite, tests/tinycplat's virttdx) */
    tinycvirt_plat_query(&info);
    CHECK(info.vendor == TINYCVIRT_VENDOR_INTEL, 2);

    /* ---- phase A: the full sequence ---------------------- */
    memset(&params, 0, sizeof params);
    params.image = "guest.ttdx";
    params.hkid = IMG_HKID;
    rc = tinyctdx_create(&params, &id);
    CHECK(rc == 0 && id != 0, 10);
    rc = tinyctdx_status(id, &st);
    CHECK(rc == 0 && st.stage == TINYCTDX_STAGE_FEEDING
          && st.total_pages == IMG_PAGES && st.pages_fed == 0, 11);

    rc = tinyctdx_load(id, 2, &n);
    CHECK(rc == 0 && n == 2, 12);
    rc = tinyctdx_status(id, &st);
    CHECK(rc == 0 && st.pages_fed == 2, 13);
    rc = tinyctdx_load(id, 32, &n);
    CHECK(rc == 0 && n == 3, 14);
    rc = tinyctdx_load(id, 32, &n);
    CHECK(rc == 0 && n == 0, 15);   /* past the end: feeds none */

    rc = tinyctdx_init(id, meas);
    CHECK(rc == 0, 16);
    CHECK(memcmp(meas, expected_meas, sizeof meas) == 0, 17);
    CHECK(memcmp(meas, tdxsvc_mock_mrtd, sizeof meas) == 0, 18);

    rc = tinyctdx_status(id, &st);
    CHECK(rc == 0 && st.stage == TINYCTDX_STAGE_LAUNCHED
          && st.pages_fed == IMG_PAGES && st.has_measurement
          && memcmp(st.measurement, expected_meas, 48) == 0, 19);

    /* the quote exchange: a report the program hands over,
     * the service side's quote back */
    memset(&rep, 0, sizeof rep);
    for (i = 0; i < 64; i++)
        rep.reportdata[i] = (uint8_t)i;
    for (i = 0; i < TINYCVIRT_TDX_TDREPORT_SIZE; i++)
        rep.tdreport[i] = (uint8_t)(i * 3u + 1u);
    qlen = sizeof quote;
    rc = tinyctdx_quote(id, &rep, quote, &qlen);
    CHECK(rc == 0, 20);
    CHECK(qlen == TDXSVC_MOCK_QUOTE_LEN, 21);
    CHECK(memcmp(quote, "TDXQUOTE", 8) == 0, 22);
    for (i = 8; i < TDXSVC_MOCK_QUOTE_LEN; i++)
        CHECK(quote[i] == (uint8_t)(0x71u + i), 23);
    CHECK(tdxsvc_mock_quote_calls == 1, 24);
    CHECK(tdxsvc_mock_quote_report_sum
          == fnv(rep.tdreport, TINYCVIRT_TDX_TDREPORT_SIZE), 25);
    CHECK(tinyctdx_td(id) != 0, 26);

    rc = tinyctdx_destroy(id);
    CHECK(rc == 0, 27);
    CHECK(tinyctdx_td(id) == 0, 28);
    CHECK(tinyctdx_status(id, &st) == TINYCVIRT_E_INVAL, 29);

    /* the module saw exactly the expected sequence, with the
     * expected operands */
    CHECK(tdxsvc_mock_ncalls == exp_n, 30);
    for (i = 0; i < exp_n; i++)
        CHECK(tdxsvc_mock_calls[i].leaf == exp_seq[i], 31);
    add_idx = 0;
    {
        unsigned sept_idx = 0;
        for (i = 0; i < tdxsvc_mock_ncalls; i++) {
        const struct tdxsvc_mock_call *c = &tdxsvc_mock_calls[i];
        if (c->leaf == TINYCVIRT_TDH_MNG_CREATE)
            CHECK(c->rdx == IMG_HKID, 32);
        if (c->leaf == TINYCVIRT_TDH_MNG_INIT)
            CHECK(c->sum == fnv(img_buf + IMG_PARAMS_OFF, 1024), 33);
        if (c->leaf == TINYCVIRT_TDH_VP_INIT)
            CHECK(c->rdx == 0 && c->r8 == 0, 34);
        if (c->leaf == TINYCVIRT_TDH_MEM_SEPT_ADD) {
            if (sept_idx == 0)
                CHECK(c->rcx == TINYCVIRT_TDX_GPA_LEVEL(0, 2), 35);
            if (sept_idx == 1)
                CHECK(c->rcx == TINYCVIRT_TDX_GPA_LEVEL(0, 1), 35);
            sept_idx++;
        }
        if (c->leaf == TINYCVIRT_TDH_MEM_PAGE_ADD) {
            expected_page(add_idx, page);
            CHECK((c->rcx & 0x000FFFFFFFFFF000ull)
                  == (uint64_t)add_idx * 4096, 36);
            CHECK(c->sum == fnv(page, 4096), 37);
            add_idx++;
        }
        }
    }
    CHECK(add_idx == IMG_PAGES, 38);
    CHECK(tdxsvc_rig_opens == 1 && tdxsvc_rig_closes == 1, 39);

    /* ---- phase B: the module refuses the finalize -------- */
    tdxsvc_mock_reset();
    tdxsvc_mock_fail_on(TINYCVIRT_TDH_MR_FINALIZE,
                        0x8000000000100000ull);
    rc = tinyctdx_create(&params, &id);
    CHECK(rc == 0, 40);
    rc = tinyctdx_load(id, 32, &n);
    CHECK(rc == 0 && n == IMG_PAGES, 41);
    rc = tinyctdx_init(id, meas);
    CHECK(rc == TINYCVIRT_E_IO, 42);
    rc = tinyctdx_status(id, &st);
    CHECK(rc == 0 && st.last_status == 0x8000000000100000ull, 43);
    rc = tinyctdx_load(id, 32, &n);
    CHECK(rc == TINYCVIRT_E_STATE, 44);  /* voided: destroy only */
    rc = tinyctdx_destroy(id);
    CHECK(rc == 0, 45);
    /* the refused launch was torn down, not left behind:
     * the teardown ran to its last step (the TDR reclaim,
     * after the key id was freed) */
    CHECK(tdxsvc_mock_ncalls > 2
          && tdxsvc_mock_calls[tdxsvc_mock_ncalls - 1].leaf
             == TINYCVIRT_TDH_PHYMEM_PAGE_RECLAIM
          && tdxsvc_mock_calls[tdxsvc_mock_ncalls - 2].leaf
             == TINYCVIRT_TDH_MNG_KEY_RECLAIMID, 46);
    CHECK(tdxsvc_rig_opens == 2 && tdxsvc_rig_closes == 2, 47);

    /* a fresh session works after the failure */
    tdxsvc_mock_reset();
    rc = tinyctdx_create(&params, &id);
    CHECK(rc == 0, 48);
    rc = tinyctdx_destroy(id);
    CHECK(rc == 0, 49);
    CHECK(tdxsvc_rig_opens == 3 && tdxsvc_rig_closes == 3, 50);

    /* ---- phase C: an image that is not there ------------- */
    tdxsvc_mock_reset();
    params.image = "nosuch.ttdx";
    rc = tinyctdx_create(&params, &id);
    CHECK(rc == -2, 60);            /* the opener's ENOENT */
    CHECK(tdxsvc_mock_ncalls == 0, 61);  /* no module state */
    params.image = "guest.ttdx";

    /* ---- phase D: no TDX module at all ------------------- */
    tdxsvc_mock_reset();
    tdxsvc_mock_set_absent(1);
    rc = tinyctdx_create(&params, &id);
    CHECK(rc == TINYCVIRT_E_NODEV, 70);
    /* the image the failed create opened was closed again */
    CHECK(tdxsvc_rig_opens == 4 && tdxsvc_rig_closes == 4, 71);
    tdxsvc_mock_set_absent(0);

    /* and the face works again once the module is back */
    tdxsvc_mock_reset();
    rc = tinyctdx_create(&params, &id);
    CHECK(rc == 0, 72);
    rc = tinyctdx_destroy(id);
    CHECK(rc == 0, 73);
    CHECK(tdxsvc_rig_opens == 5 && tdxsvc_rig_closes == 5, 74);

    tinycplat_puts("TDXSVC-OK\n");
    return 0;
}
