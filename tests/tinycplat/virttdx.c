/* x86_64 Intel TDX face of the bundled virtualization
 * library, verified at the level this environment supports.
 * The suite runs this payload on qemu64 with SVM removed
 * (an AMD-vendor CPU with no TDX anywhere): the gates must
 * refuse by name - module probe and TD creation with
 * E_VENDOR, before anything is issued - and everything
 * that does not need the hardware is verified as data:
 * structure layouts against the ABI's offsets, the leaf
 * numbers, the status-word decode, the TD-exit decode into
 * the shared exit struct, the ordered confidential-
 * computing verdict landing on "none", and the measured
 * launch's full SEAMCALL sequence - including the teardown
 * sequence on an injected failure - through a mock
 * transport.  No SEAMCALL instruction is ever executed
 * here: the gates and the mock stand in front of it.
 * Prints VIRTTDX-OK and returns 0 when all holds.
 */
#include "tinycvirt.h"
#include "tinycvirt-plat.h"
#include "tinycvirt-tdx.h"

static void *memset(void *s, int c, unsigned long n)
{
    uint8_t *p = (uint8_t *)s;
    unsigned long i;
    for (i = 0; i < n; i++)
        p[i] = (uint8_t)c;
    return s;
}

static int memcmp(const void *a, const void *b, unsigned long n)
{
    const uint8_t *p = (const uint8_t *)a;
    const uint8_t *q = (const uint8_t *)b;
    unsigned long i;
    for (i = 0; i < n; i++)
        if (p[i] != q[i])
            return (int)p[i] - (int)q[i];
    return 0;
}

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

#define FAIL(code) return (code)
#define OFF(st, f) ((unsigned long)&(((st *)0)->f))

/* ---- a mock SEAMCALL transport ---------------------------- */
static uint32_t mock_leaves[128];
static struct tinycvirt_tdx_args mock_args[128];
static unsigned mock_n;
static int mock_fail_leaf; /* leaf to fail, -1 for none */

static void mock_reset(void)
{
    mock_n = 0;
    mock_fail_leaf = -1;
}

static int mock_transport(void *ctx, uint32_t leaf,
                          struct tinycvirt_tdx_args *args,
                          uint64_t *status)
{
    (void)ctx;
    if (mock_n < 128) {
        mock_leaves[mock_n] = leaf;
        mock_args[mock_n] = *args;
    }
    mock_n++;
    if ((int)leaf == mock_fail_leaf) {
        *status = 0x8000000000000042ull; /* a plain error status */
        return 0;
    }
    if (leaf == TINYCVIRT_TDH_MNG_RD)
        args->rdx = args->rdx & 0xffffffffull; /* value := field */
    *status = 0;
    return 0;
}

/* ---- a mock quote exchange -------------------------------- */
static const uint8_t *quote_seen_report;
static uint32_t quote_seen_len;

static int mock_quote(void *ctx, const uint8_t *tdreport,
                      uint32_t tdreport_len, uint8_t *quote,
                      uint32_t *quote_len)
{
    static const char q[5] = { 'Q', 'U', 'O', 'T', 'E' };
    unsigned i;
    (void)ctx;
    quote_seen_report = tdreport;
    quote_seen_len = tdreport_len;
    if (*quote_len < 5)
        return TINYCVIRT_E_NOMEM;
    for (i = 0; i < 5; i++)
        quote[i] = (uint8_t)q[i];
    *quote_len = 5;
    return 0;
}

static uint8_t td_pool[256 * 1024] __attribute__((aligned(4096)));
static uint8_t dummy_tdr[4096] __attribute__((aligned(4096)));
static uint8_t img_page[4096] __attribute__((aligned(4096)));
static struct tinycvirt_tdx_params params_buf
    __attribute__((aligned(1024)));
static struct tinycvirt_tdx_sys_info sysinfo_buf
    __attribute__((aligned(1024)));
static struct tinycvirt_tdx_cmr cmr_buf[TINYCVIRT_TDX_MAX_CMRS]
    __attribute__((aligned(512)));

static void build_td(struct tinycvirt_tdx_td *td)
{
    memset(td, 0, sizeof *td);
    tinycvirt_pool_init(&td->pool, td_pool, sizeof td_pool);
    td->tdr_pa = (uint64_t)(unsigned long)dummy_tdr;
    td->state = TINYCVIRT_TDX_TD_CREATED;
    tinycvirt_tdx_td_set_transport(td, mock_transport, 0);
}

int main(void)
{
    struct tinycvirt_plat_info info;
    struct tinycvirt_cc_verdict verdict;
    struct tinycvirt_tdx_td td;
    struct tinycvirt_tdx_vp vp;
    uint64_t raw;
    int rc;

    tinycplat_console_bringup(0);

    /* ---- structure layouts against the ABI ---------------- */
    if (sizeof(struct tinycvirt_tdx_params) != 1024)
        FAIL(10);
    if (OFF(struct tinycvirt_tdx_params, attributes) != 0x00)
        FAIL(11);
    if (OFF(struct tinycvirt_tdx_params, xfam) != 0x08)
        FAIL(12);
    if (OFF(struct tinycvirt_tdx_params, max_vcpus) != 0x10)
        FAIL(13);
    if (OFF(struct tinycvirt_tdx_params, eptp_controls) != 0x18)
        FAIL(14);
    if (OFF(struct tinycvirt_tdx_params, exec_controls) != 0x20)
        FAIL(15);
    if (OFF(struct tinycvirt_tdx_params, tsc_frequency) != 0x28)
        FAIL(16);
    if (OFF(struct tinycvirt_tdx_params, mrconfigid) != 0x50)
        FAIL(17);
    if (OFF(struct tinycvirt_tdx_params, mrowner) != 0x80)
        FAIL(18);
    if (OFF(struct tinycvirt_tdx_params, mrownerconfig) != 0xB0)
        FAIL(19);
    if (OFF(struct tinycvirt_tdx_params, cpuid_values) != 0x100)
        FAIL(20);
    if (sizeof(struct tinycvirt_tdx_cpuid_value) != 16)
        FAIL(21);
    /* the fixed part ends at 132 (num_cpuid_config at 0x80,
     * 4 bytes); sizeof rounds up to the struct's 8-byte
     * alignment */
    if (sizeof(struct tinycvirt_tdx_sys_info) != 136)
        FAIL(22);
    if (OFF(struct tinycvirt_tdx_sys_info, vendor_id) != 0x04)
        FAIL(23);
    if (OFF(struct tinycvirt_tdx_sys_info, build_date) != 0x08)
        FAIL(24);
    if (OFF(struct tinycvirt_tdx_sys_info, build_num) != 0x0C)
        FAIL(25);
    if (OFF(struct tinycvirt_tdx_sys_info, major_version) != 0x10)
        FAIL(26);
    if (OFF(struct tinycvirt_tdx_sys_info, max_tdmrs) != 0x20)
        FAIL(27);
    if (OFF(struct tinycvirt_tdx_sys_info, tdcs_base_size) != 0x30)
        FAIL(28);
    if (OFF(struct tinycvirt_tdx_sys_info, tdvps_base_size) != 0x34)
        FAIL(29);
    if (OFF(struct tinycvirt_tdx_sys_info, attributes_fixed0) != 0x40)
        FAIL(30);
    if (OFF(struct tinycvirt_tdx_sys_info, num_cpuid_config) != 0x80)
        FAIL(31);
    if (sizeof(struct tinycvirt_tdx_cpuid_config) != 24)
        FAIL(32);
    if (sizeof(struct tinycvirt_tdx_cmr) != 16)
        FAIL(33);
    if (sizeof(struct tinycvirt_tdx_args) != 48)
        FAIL(34);
    if (sizeof(struct tinycvirt_tdx_report) !=
        TINYCVIRT_TDX_REPORTDATA_SIZE + TINYCVIRT_TDX_TDREPORT_SIZE)
        FAIL(35);

    /* ---- leaf numbers -------------------------------------- */
    {
        static const struct { uint32_t leaf, want; } lt[] = {
            { TINYCVIRT_TDH_VP_ENTER, 0 },
            { TINYCVIRT_TDH_MNG_ADDCX, 1 },
            { TINYCVIRT_TDH_MEM_PAGE_ADD, 2 },
            { TINYCVIRT_TDH_MEM_SEPT_ADD, 3 },
            { TINYCVIRT_TDH_VP_ADDCX, 4 },
            { TINYCVIRT_TDH_MEM_PAGE_AUG, 6 },
            { TINYCVIRT_TDH_MNG_KEY_CONFIG, 8 },
            { TINYCVIRT_TDH_MNG_CREATE, 9 },
            { TINYCVIRT_TDH_VP_CREATE, 10 },
            { TINYCVIRT_TDH_MNG_RD, 11 },
            { TINYCVIRT_TDH_MR_EXTEND, 16 },
            { TINYCVIRT_TDH_MR_FINALIZE, 17 },
            { TINYCVIRT_TDH_MNG_KEY_FREEID, 20 },
            { TINYCVIRT_TDH_MNG_INIT, 21 },
            { TINYCVIRT_TDH_VP_INIT, 22 },
            { TINYCVIRT_TDH_VP_RD, 26 },
            { TINYCVIRT_TDH_MNG_KEY_RECLAIMID, 27 },
            { TINYCVIRT_TDH_PHYMEM_PAGE_RECLAIM, 28 },
            { TINYCVIRT_TDH_SYS_KEY_CONFIG, 31 },
            { TINYCVIRT_TDH_SYS_INFO, 32 },
            { TINYCVIRT_TDH_SYS_INIT, 33 },
            { TINYCVIRT_TDH_SYS_LP_INIT, 35 },
            { TINYCVIRT_TDH_MEM_TRACK, 38 },
            { TINYCVIRT_TDH_VP_WR, 43 },
            { TINYCVIRT_TDH_SYS_LP_SHUTDOWN, 44 },
            { TINYCVIRT_TDH_SYS_CONFIG, 45 },
            { TINYCVIRT_TDH_SYS_SHUTDOWN, 52 },
            { TINYCVIRT_TDH_SYS_UPDATE, 53 },
            { TINYCVIRT_TDX_TDG_MR_REPORT, 4 }
        };
        unsigned i;
        for (i = 0; i < sizeof lt / sizeof lt[0]; i++)
            if (lt[i].leaf != lt[i].want)
                FAIL(40);
    }

    /* ---- the status word, as data --------------------------- */
    if (TINYCVIRT_TDX_STATUS_VMFAILINVALID != 0x8000FF00FFFF0000ull)
        FAIL(50);
    if (tinycvirt_tdx_status_classify(0) != TINYCVIRT_TDX_ST_OK)
        FAIL(51);
    if (tinycvirt_tdx_status_classify(TINYCVIRT_TDX_STATUS_VMFAILINVALID)
        != TINYCVIRT_TDX_ST_VMFAILINVALID)
        FAIL(52);
    if (tinycvirt_tdx_status_classify(0x8000000000000001ull)
        != TINYCVIRT_TDX_ST_ERROR)
        FAIL(53);
    if (tinycvirt_tdx_status_classify(0x8000000000000001ull |
                                      (1ull << 62))
        != TINYCVIRT_TDX_ST_NON_RECOVERABLE)
        FAIL(54);
    if (tinycvirt_tdx_status_classify(0x8000000000000001ull |
                                      (1ull << 61))
        != TINYCVIRT_TDX_ST_FATAL)
        FAIL(55);
    /* 0x8000050200000007: class byte (bits 47:40) is 0x05,
     * detail byte (bits 39:32) is 0x02, operand is 7 */
    if (tinycvirt_tdx_status_error_class(0x8000050200000007ull) != 0x05)
        FAIL(56);
    if (tinycvirt_tdx_status_operand(0x8000050200000007ull) != 7)
        FAIL(57);
    if (tinycvirt_tdx_status_is_error(0) ||
        !tinycvirt_tdx_status_is_error(TINYCVIRT_TDX_STATUS_VMFAILINVALID))
        FAIL(58);

    /* ---- field identifiers and GPA/level operands ----------- */
    if (TINYCVIRT_TDX_FIELD_ID(17, 10) != ((17ull << 56) | 10ull))
        FAIL(60);
    if (TINYCVIRT_TDX_FIELD_NON_ARCH != (1ull << 63))
        FAIL(61);
    if (TINYCVIRT_TDX_GPA_LEVEL(0x100000, 1) != 0x100001ull)
        FAIL(62);
    if (TINYCVIRT_TDX_GPA_LEVEL(0x123456000ull, 2) != 0x123456002ull)
        FAIL(63);

    /* ---- this CPU: AMD, no TDX; the ordered verdict --------- */
    rc = tinycvirt_plat_query(&info);
    if (rc != 0)
        FAIL(70);
    if (info.vendor != TINYCVIRT_VENDOR_AMD)
        FAIL(71);
    if (!streq(info.vendor_str, "AuthenticAMD"))
        FAIL(72);
    if (info.caps & TINYCVIRT_CAP_TDX)
        FAIL(73);
    rc = tinycvirt_plat_cc_probe(&verdict);
    if (rc != 0)
        FAIL(74);
    /* SGX step: wrong vendor.  TDX step: wrong vendor.  SEV
     * step: SNP absent under this CPU model.  The walk runs
     * out: confidential computing is not supported here. */
    if (verdict.kind != TINYCVIRT_CC_NONE ||
        verdict.stopped_at != TINYCVIRT_CC_NONE)
        FAIL(75);
    if (verdict.sgx_found || verdict.tdx_found || verdict.sev_found)
        FAIL(76);
    if (verdict.vendor != TINYCVIRT_VENDOR_AMD)
        FAIL(77);
    if (!streq(tinycvirt_plat_cc_name(TINYCVIRT_CC_NONE), "none") ||
        !streq(tinycvirt_plat_cc_name(TINYCVIRT_CC_SGX), "SGX") ||
        !streq(tinycvirt_plat_cc_name(TINYCVIRT_CC_TDX), "TDX") ||
        !streq(tinycvirt_plat_cc_name(TINYCVIRT_CC_SEV), "SEV"))
        FAIL(78);
    /* the unified face's selection is untouched by all this */
    if (tinycvirt_x86_backend_probe() != TINYCVIRT_E_NODEV)
        FAIL(79);

    /* ---- the gates refuse by name, issuing nothing ---------- */
    raw = 0xdeadbeef;
    rc = tinycvirt_tdx_module_probe(&sysinfo_buf, cmr_buf, &raw);
    if (rc != TINYCVIRT_E_VENDOR)
        FAIL(80);
    if (raw != 0)
        FAIL(81);
    rc = tinycvirt_tdx_td_create(&td, td_pool, sizeof td_pool, 1, 2);
    if (rc != TINYCVIRT_E_VENDOR)
        FAIL(82);
    rc = tinycvirt_tdx_sys_lp_init();
    if (rc != TINYCVIRT_E_VENDOR)
        FAIL(83);

    /* ---- the raw transport, through a registered mock ------- */
    mock_reset();
    tinycvirt_tdx_seamcall_register(mock_transport, 0);
    {
        struct tinycvirt_tdx_args a;
        uint64_t st = 0xffff;
        memset(&a, 0, sizeof a);
        a.rcx = 0x1000;
        rc = tinycvirt_tdx_seamcall(TINYCVIRT_TDH_SYS_INFO, &a, &st);
        if (rc != 0 || st != 0 || mock_n != 1 ||
            mock_leaves[0] != TINYCVIRT_TDH_SYS_INFO ||
            mock_args[0].rcx != 0x1000)
            FAIL(90);
    }
    tinycvirt_tdx_seamcall_register(0, 0);

    /* ---- TD-exit decode, as data ----------------------------- */
    {
        struct tinycvirt_tdx_enter_out rawx;
        struct tinycvirt_exit e;


        memset(&rawx, 0, sizeof rawx);
        rawx.rcx = 10;
        tinycvirt_tdx_decode_exit(&rawx, &e);
        if (e.reason != TINYCVIRT_EXIT_CPUID || e.basic != 10)
            FAIL(100);

        memset(&rawx, 0, sizeof rawx);
        rawx.rcx = 48;
        rawx.r8 = 0x5000;
        tinycvirt_tdx_decode_exit(&rawx, &e);
        if (e.reason != TINYCVIRT_EXIT_MMIO || e.guest_phys != 0x5000)
            FAIL(101);

        memset(&rawx, 0, sizeof rawx);
        rawx.rcx = 30;
        rawx.rdx = (0x3F8ull << 16) | (1ull << 3) | 2ull;
        tinycvirt_tdx_decode_exit(&rawx, &e);
        if (e.reason != TINYCVIRT_EXIT_IO || e.io_port != 0x3F8 ||
            !e.io_is_in || e.io_size != 3 || e.io_is_string)
            FAIL(102);

        memset(&rawx, 0, sizeof rawx);
        rawx.rcx = 52; /* TDCALL */
        tinycvirt_tdx_decode_exit(&rawx, &e);
        if (e.reason != TINYCVIRT_EXIT_HYPERCALL)
            FAIL(103);

        memset(&rawx, 0, sizeof rawx);
        rawx.rcx = 0;
        rawx.r9 = (1ull << 31) | (3ull << 8);
        tinycvirt_tdx_decode_exit(&rawx, &e);
        if (e.reason != TINYCVIRT_EXIT_EXCEPTION ||
            e.intr_info != rawx.r9)
            FAIL(104);

        memset(&rawx, 0, sizeof rawx);
        rawx.rcx = 31;
        tinycvirt_tdx_decode_exit(&rawx, &e);
        if (e.reason != TINYCVIRT_EXIT_MSR)
            FAIL(105);

        memset(&rawx, 0, sizeof rawx);
        rawx.rcx = 99;
        tinycvirt_tdx_decode_exit(&rawx, &e);
        if (e.reason != TINYCVIRT_EXIT_UNKNOWN || e.basic != 99)
            FAIL(106);

        memset(&rawx, 0, sizeof rawx);
        rawx.rcx = 1;
        tinycvirt_tdx_decode_exit(&rawx, &e);
        if (e.reason != TINYCVIRT_EXIT_INTERRUPT)
            FAIL(107);

        memset(&rawx, 0, sizeof rawx);
        rawx.rcx = 2;
        tinycvirt_tdx_decode_exit(&rawx, &e);
        if (e.reason != TINYCVIRT_EXIT_SHUTDOWN)
            FAIL(108);
    }

    /* ---- run before launch refuses by name ------------------- */
    build_td(&td);
    memset(&vp, 0, sizeof vp);
    vp.td = &td;
    rc = tinycvirt_tdx_vp_run(&vp);
    if (rc != TINYCVIRT_E_STATE)
        FAIL(110);

    /* ---- the measured launch, as a recorded sequence --------- */
    {
        static const uint32_t want_seq[31] = {
            21, 10, 4, 4, 22, 3, 3, 2,
            16, 16, 16, 16, 16, 16, 16, 16,
            16, 16, 16, 16, 16, 16, 16, 16,
            17, 11, 11, 11, 11, 11, 11
        };
        struct tinycvirt_tdx_launch desc;
        struct tinycvirt_tdx_image_page page;
        uint8_t mrtd[48];
        unsigned i;

        memset(&params_buf, 0, sizeof params_buf);
        params_buf.max_vcpus = 1;
        for (i = 0; i < sizeof img_page; i++)
            img_page[i] = (uint8_t)(i & 0xFF);
        page.gpa = 0x100000;
        page.data = img_page;
        memset(&desc, 0, sizeof desc);
        desc.params = &params_buf;
        desc.pages = &page;
        desc.npages = 1;
        desc.base_gpa = 0x100000;
        desc.nr_vp_pages = 2;
        desc.vp_init_rcx = 0x1234;
        desc.vp_x2apic_id = 7;
        desc.mrtd_field = 0xABCDEF00ull;

        build_td(&td);
        mock_reset();
        rc = tinycvirt_tdx_launch_measured(&td, &desc, &vp, mrtd);
        if (rc != 0)
            FAIL(120);
        if (td.state != TINYCVIRT_TDX_TD_LAUNCHED)
            FAIL(121);
        if (mock_n != 31)
            FAIL(122);
        for (i = 0; i < 31; i++)
            if (mock_leaves[i] != want_seq[i])
                FAIL(123);
        /* operand spot checks */
        if (mock_args[0].rcx != (uint64_t)(unsigned long)dummy_tdr ||
            mock_args[0].rdx != (uint64_t)(unsigned long)&params_buf)
            FAIL(124);
        if (mock_args[4].rdx != 0x1234 || mock_args[4].r8 != 7)
            FAIL(125);
        if ((mock_args[5].rcx & 7) != 2)  /* SEPT level 1G */
            FAIL(126);
        if ((mock_args[6].rcx & 7) != 1)  /* SEPT level 2M */
            FAIL(127);
        if (mock_args[7].rcx != 0x100000 ||
            mock_args[7].r9 != (uint64_t)(unsigned long)img_page ||
            mock_args[7].r8 == 0 ||
            (mock_args[7].r8 & 0xFFF) != 0)
            FAIL(128);
        for (i = 0; i < 16; i++)
            if (mock_args[8 + i].rcx != 0x100000 + i * 256)
                FAIL(129);
        for (i = 0; i < 6; i++)
            if (mock_args[25 + i].rdx != 0xABCDEF00ull + i)
                FAIL(130);
        /* the readback assembled the mock's per-element values */
        for (i = 0; i < 6; i++) {
            uint64_t v = 0xABCDEF00ull + i;
            unsigned k;
            for (k = 0; k < 8; k++)
                if (mrtd[i * 8 + k] != (uint8_t)((v >> (8 * k)) & 0xFF))
                    FAIL(131);
        }
        if (td.nvps != 1 || td.npages != 6)
            FAIL(132);
    }

    /* ---- an injected failure tears the TD down, in order ----- */
    {
        static const uint32_t want_tail[11] = {
            18, 19, 38, 28, 28, 28, 28, 28, 28, 27, 28
        };
        struct tinycvirt_tdx_launch desc;
        struct tinycvirt_tdx_image_page page;
        uint8_t mrtd[48];
        unsigned i;

        page.gpa = 0x100000;
        page.data = img_page;
        memset(&desc, 0, sizeof desc);
        desc.params = &params_buf;
        desc.pages = &page;
        desc.npages = 1;
        desc.base_gpa = 0x100000;
        desc.nr_vp_pages = 2;
        desc.vp_init_rcx = 0x1234;
        desc.vp_x2apic_id = 7;
        desc.mrtd_field = 0xABCDEF00ull;

        build_td(&td);
        mock_reset();
        mock_fail_leaf = TINYCVIRT_TDH_MR_FINALIZE;
        rc = tinycvirt_tdx_launch_measured(&td, &desc, &vp, mrtd);
        if (rc != TINYCVIRT_E_IO)
            FAIL(140);
        if (td.state != TINYCVIRT_TDX_TD_TORN_DOWN)
            FAIL(141);
        /* 25 launch calls through the failed FINALIZE, then
         * the 11-call teardown */
        if (mock_n != 36)
            FAIL(142);
        if (mock_leaves[24] != TINYCVIRT_TDH_MR_FINALIZE)
            FAIL(143);
        for (i = 0; i < 11; i++)
            if (mock_leaves[25 + i] != want_tail[i])
                FAIL(144);
    }

    /* ---- the attestation handoff ------------------------------ */
    {
        struct tinycvirt_tdx_report report;
        uint8_t quote[64];
        uint32_t qlen;

        memset(&report, 0, sizeof report);
        qlen = sizeof quote;
        rc = tinycvirt_tdx_quote_handoff(&report, 0, 0, quote, &qlen);
        if (rc != TINYCVIRT_E_NODEV)
            FAIL(150);
        qlen = sizeof quote;
        rc = tinycvirt_tdx_quote_handoff(&report, mock_quote, 0,
                                         quote, &qlen);
        if (rc != 0 || qlen != 5)
            FAIL(151);
        if (memcmp(quote, "QUOTE", 5) != 0)
            FAIL(152);
        if (quote_seen_report != report.tdreport ||
            quote_seen_len != TINYCVIRT_TDX_TDREPORT_SIZE)
            FAIL(153);
    }

    tinycplat_puts("VIRTTDX-OK\n");
    return 0;
}
