/* sevsvc.c - the sevsvc acceptance payload: a flat program
 * that drives the SEV assistant face (tinycsev.h) through its
 * whole lifecycle against the rig's doubles (rig.c), and
 * asserts each step against independently computed values.
 *
 * The program is written the way a program using this face is
 * written: enable the service, create a session on a named
 * boot image, load it in batches, init and pin the returned
 * measurement against the offline value for the same image,
 * quote, destroy.  The failure phases use the same calls.
 */
#include "tinycplat.h"
#include "tinycsev.h"
#include "tinycvirt.h"
#include "tinycvirt-sev.h"
#include "tinycvirt-svc.h"
#include "tinycsnp-ld.h"
#include "tinycsvc-proto.h"
#include "rig.h"

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);
extern int memcmp(const void *a, const void *b, unsigned long n);

static int fails;
#define CHECK(cond, n) do { \
    if (!(cond)) { \
        tinycplat_puts("SEVSVC-FAIL " #n "\n"); \
        fails++; \
        return (n); \
    } \
} while (0)

/* ---------------------------------------------------------- */
/* The boot image the program names                            */
/* ---------------------------------------------------------- */

#define IMG_KERNEL_LEN 9000u    /* 3 layout pages */
#define IMG_RAMFS_LEN  5000u    /* 2 layout pages */
#define IMG_HDR_OFF    0u
#define IMG_KERNEL_OFF 4096u
#define IMG_RAMFS_OFF  (4096u + 12288u)
#define IMG_SIZE       (IMG_RAMFS_OFF + 8192u)

static uint8_t img_buf[IMG_SIZE] __attribute__((aligned(4096)));
static struct tinycsnp_boot_cfg img_cfg;

static void build_image(void)
{
    struct tinycsev_image_hdr *h =
        (struct tinycsev_image_hdr *)img_buf;
    unsigned i;

    memset(img_buf, 0, sizeof img_buf);
    for (i = 0; i < IMG_KERNEL_LEN; i++)
        img_buf[IMG_KERNEL_OFF + i] = (uint8_t)(i * 7u + 3u);
    for (i = 0; i < IMG_RAMFS_LEN; i++)
        img_buf[IMG_RAMFS_OFF + i] = (uint8_t)(i * 13u + 0x40u);

    h->magic = TINYCSEV_IMAGE_MAGIC;
    h->version = 1;
    h->kernel_off = IMG_KERNEL_OFF;
    h->kernel_len = IMG_KERNEL_LEN;
    h->ramfs_off = IMG_RAMFS_OFF;
    h->ramfs_len = IMG_RAMFS_LEN;
    h->mem_size = 256ull * 1024 * 1024;
    h->entry_rip = 0x100000;
    h->entry_rsp = 0x80000;
    h->entry_cr3 = 0x1000;
    memcpy(h->cmdline, "console=ttyS0 sevsvc", 21);

    memset(&img_cfg, 0, sizeof img_cfg);
    img_cfg.mem_size = h->mem_size;
    img_cfg.entry_rip = h->entry_rip;
    img_cfg.entry_rsp = h->entry_rsp;
    img_cfg.entry_cr3 = h->entry_cr3;
    img_cfg.cmdline = "console=ttyS0 sevsvc";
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
/* The expected layout walk, computed independently            */
/* ---------------------------------------------------------- */

#define EXP_MAX_PAGES 32
static uint64_t exp_gpa[EXP_MAX_PAGES];
static uint32_t exp_type[EXP_MAX_PAGES];
static uint64_t exp_sum[EXP_MAX_PAGES];
static unsigned exp_n;

static uint64_t fnv(const uint8_t *p)
{
    uint64_t h = 1469598103934665603ull;
    unsigned i;
    for (i = 0; i < 4096; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

static unsigned upd_type_of(unsigned ld_type)
{
    switch (ld_type) {
    case TINYCSNP_LD_PAGE_NORMAL:  return TINYCVIRT_SNP_UPD_PAGE_NORMAL;
    case TINYCSNP_LD_PAGE_VMSA:    return TINYCVIRT_SNP_UPD_PAGE_VMSA;
    case TINYCSNP_LD_PAGE_ZERO:    return TINYCVIRT_SNP_UPD_PAGE_ZERO;
    case TINYCSNP_LD_PAGE_SECRETS: return TINYCVIRT_SNP_UPD_PAGE_SECRETS;
    case TINYCSNP_LD_PAGE_CPUID:   return TINYCVIRT_SNP_UPD_PAGE_CPUID;
    default:                       return 0xFF;
    }
}

static int exp_cb(void *ctx, unsigned page_type, uint64_t gpa,
                  const uint8_t page[TINYCSNP_PAGE_SIZE])
{
    (void)ctx;
    if (exp_n < EXP_MAX_PAGES) {
        exp_gpa[exp_n] = gpa;
        exp_type[exp_n] = upd_type_of(page_type);
        exp_sum[exp_n] = fnv(page);
    }
    exp_n++;
    return 0;
}

/* ---------------------------------------------------------- */

int main(void)
{
    struct tinycvirt_svc_options opts;
    struct tinycsev_params params;
    struct tinycsev_status st;
    struct tinycsev_report rep;
    uint8_t expected_meas[TINYCSHA384_DIGEST_SIZE];
    uint8_t meas[TINYCSHA384_DIGEST_SIZE];
    uint32_t id = 0, n = 0;
    unsigned fed, i;
    int rc;

    build_image();
    build_svc_image();
    sevsvc_rig_add_image("boot.tsev", img_buf, IMG_SIZE);

    memset(&opts, 0, sizeof opts);
    opts.enable = 1;
    opts.image = svc_img;
    opts.image_size = sizeof svc_img;
    rc = tinycvirt_svc_enable(&opts);
    CHECK(rc == 0, 1);

    sevsvc_rig_install_mock();
    sevsvc_mock_reset();

    /* the offline expectation for this boot image */
    exp_n = 0;
    rc = tinycsnp_layout_emit(img_buf + IMG_KERNEL_OFF, IMG_KERNEL_LEN,
                              img_buf + IMG_RAMFS_OFF, IMG_RAMFS_LEN,
                              &img_cfg, exp_cb, 0);
    CHECK(rc == 0 && exp_n == 9, 2);
    rc = tinycsnp_measure(img_buf + IMG_KERNEL_OFF, IMG_KERNEL_LEN,
                          img_buf + IMG_RAMFS_OFF, IMG_RAMFS_LEN,
                          &img_cfg, expected_meas);
    CHECK(rc == 0, 3);

    /* ---- phase A: the full sequence ---------------------- */
    memset(&params, 0, sizeof params);
    params.image = "boot.tsev";
    params.policy = (1ull << 16) | 3ull;   /* SMT allowed, ABI 3.0 */
    rc = tinycsev_create(&params, &id);
    CHECK(rc == 0 && id != 0, 10);
    rc = tinycsev_status(id, &st);
    CHECK(rc == 0 && st.stage == TINYCSEV_STAGE_FEEDING
          && st.total_pages == 9 && st.pages_fed == 0, 11);

    fed = 0;
    for (;;) {
        rc = tinycsev_load(id, 4, &n);
        CHECK(rc == 0, 12);
        if (n == 0)
            break;
        fed += n;
        CHECK(fed <= 9, 13);
    }
    CHECK(fed == 9, 14);
    rc = tinycsev_load(id, 4, &n);
    CHECK(rc == 0 && n == 0, 15);   /* past the end: feeds none */

    rc = tinycsev_init(id, meas);
    CHECK(rc == 0, 16);
    CHECK(memcmp(meas, expected_meas, sizeof meas) == 0, 17);

    /* the firmware saw exactly the measured sequence */
    CHECK(sevsvc_mock_ncmds == 13, 18);
    CHECK(sevsvc_mock_cmds[0] == TINYCVIRT_PSP_CMD_SNP_GCTX_CREATE
          && sevsvc_mock_cmds[1] == TINYCVIRT_PSP_CMD_SNP_LAUNCH_START
          && sevsvc_mock_cmds[11] == TINYCVIRT_PSP_CMD_SNP_LAUNCH_FINISH
          && sevsvc_mock_cmds[12] == TINYCVIRT_PSP_CMD_SNP_ACTIVATE, 19);
    for (i = 0; i < 9; i++)
        CHECK(sevsvc_mock_cmds[2 + i]
              == TINYCVIRT_PSP_CMD_SNP_LAUNCH_UPDATE, 20);
    CHECK(sevsvc_mock_start_policy == params.policy, 21);
    CHECK(sevsvc_mock_nupd == 9, 22);
    for (i = 0; i < 9; i++) {
        CHECK(sevsvc_mock_upd_gpa[i] == exp_gpa[i], 23);
        CHECK(sevsvc_mock_upd_type[i] == exp_type[i], 24);
        CHECK(sevsvc_mock_upd_sum[i] == exp_sum[i], 25);
    }

    rc = tinycsev_status(id, &st);
    CHECK(rc == 0 && st.stage == TINYCSEV_STAGE_LAUNCHED
          && st.pages_fed == 9 && st.has_measurement
          && memcmp(st.measurement, expected_meas, 48) == 0, 26);

    rc = tinycsev_quote(id, &rep);
    CHECK(rc == 0, 27);
    CHECK(rep.policy == SEVSVC_MOCK_GS_POLICY, 28);
    for (i = 0; i < 48; i++)
        CHECK(rep.measurement[i] == (uint8_t)(0xA0 + i), 29);
    for (i = 0; i < 32; i++)
        CHECK(rep.host_data[i] == (uint8_t)(0x50 + i), 30);
    CHECK(tinycsev_vm(id) != 0, 31);

    rc = tinycsev_destroy(id);
    CHECK(rc == 0, 32);
    CHECK(sevsvc_mock_ncmds == 15, 33);
    CHECK(sevsvc_mock_cmds[13]
             == TINYCVIRT_PSP_CMD_SNP_GUEST_STATUS, 38);
    CHECK(sevsvc_mock_cmds[14]
             == TINYCVIRT_PSP_CMD_SNP_DECOMMISSION, 39);
    CHECK(sevsvc_rig_opens == 1 && sevsvc_rig_closes == 1, 34);

    /* ---- phase B: the firmware refuses the finish -------- */
    sevsvc_mock_reset();
    sevsvc_mock_fail_on(TINYCVIRT_PSP_CMD_SNP_LAUNCH_FINISH, 0x0D);
    rc = tinycsev_create(&params, &id);
    CHECK(rc == 0, 40);
    fed = 0;
    for (;;) {
        rc = tinycsev_load(id, 32, &n);
        CHECK(rc == 0, 41);
        if (n == 0)
            break;
        fed += n;
    }
    CHECK(fed == 9, 42);
    rc = tinycsev_init(id, meas);
    CHECK(rc == TINYCVIRT_E_IO, 43);
    rc = tinycsev_status(id, &st);
    CHECK(rc == 0 && st.last_fw_error == 0x0D, 44);
    rc = tinycsev_destroy(id);
    CHECK(rc == 0, 45);
    /* the refused launch was decommissioned, not left behind */
    CHECK(sevsvc_mock_cmds[sevsvc_mock_ncmds - 1]
          == TINYCVIRT_PSP_CMD_SNP_DECOMMISSION, 46);
    CHECK(sevsvc_rig_opens == 2 && sevsvc_rig_closes == 2, 47);

    /* a fresh session works after the failure */
    sevsvc_mock_reset();
    rc = tinycsev_create(&params, &id);
    CHECK(rc == 0, 48);
    rc = tinycsev_destroy(id);
    CHECK(rc == 0, 49);
    CHECK(sevsvc_rig_opens == 3 && sevsvc_rig_closes == 3, 50);

    /* ---- phase C: an image that is not there ------------- */
    sevsvc_mock_reset();
    params.image = "nosuch.tsev";
    rc = tinycsev_create(&params, &id);
    CHECK(rc == -2, 60);            /* the opener's ENOENT */
    CHECK(sevsvc_mock_ncmds == 0, 61);  /* no firmware state */
    params.image = "boot.tsev";

    /* ---- phase D: no SNP transport at all ---------------- */
    sevsvc_rig_remove_mock();
    rc = tinycsev_create(&params, &id);
    CHECK(rc == TINYCVIRT_E_NODEV, 70);
    /* the image the failed create opened was closed again */
    CHECK(sevsvc_rig_opens == 4 && sevsvc_rig_closes == 4, 71);
    sevsvc_rig_install_mock();

    tinycplat_puts("SEVSVC-OK\n");
    return 0;
}
