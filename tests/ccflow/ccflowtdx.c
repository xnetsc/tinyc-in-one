/* ccflowtdx.c - the TDX wiring of the unified
 * confidential-computing flow (round 192), driven through
 * the TDX assistant face (tinyctdx.h) against the tdxsvc
 * rig's doubles.
 *
 * The image under test is not a synthetic pattern: it is
 * the flow's fixed boot item for x86_64 - the same guest
 * kernel and the same checker-carrying ramfs the other
 * technologies boot - packed into the TDX face's container
 * (tinyctdx_image_hdr + params page) by the run script and
 * embedded here as ccflowtdx-image.h.  What this payload
 * proves is the wiring: the flow's steps (create -> load in
 * batches -> init and receive the measurement -> destroy)
 * consume that container through the same calls every other
 * technology's flow uses, and the measurement the face
 * returns is the module double's fold over exactly the
 * container's TD_PARAMS and layout pages (kernel pages,
 * then ramfs pages, tails zero-padded, from the container's
 * base GPA) - recomputed here from the container bytes
 * independently.
 *
 * The doubles stand in for a TDX module and a service VM;
 * neither exists in this environment, and no real TD launch
 * is claimed - the round's CHECK names it unverified,
 * pending TDX hardware, with the same evidence wording as
 * rounds 168/176.  What is asserted is the protocol, the
 * page sequence and the bookkeeping, over the real boot
 * item's bytes.
 */
#include "tinycplat.h"
#include "tinyctdx.h"
#include "tinycvirt.h"
#include "tinycvirt-plat.h"
#include "tinycvirt-tdx.h"
#include "tinycvirt-svc.h"
#include "tinycsvc-proto.h"
#include "rig.h"
#include "ccflowtdx-disk.h" /* generated: where the TTDX
                               * container sits on the boot
                               * disk and in memory */

/* The container is too large to embed in the payload (the
 * boot stub's geometry caps an embedded image well below
 * the boot item's size), so the run script appends it to
 * the disk image behind the payload and this program reads
 * it into a fixed high buffer with ATA PIO before
 * registering it with the rig - the same bytes, carried
 * the way this rig can carry them. */
#define TTDX_BUF ((uint8_t *)(unsigned long)CCFLOW_TTDX_ADDR)

static int ata_read_container(void)
{
    uint32_t lba = CCFLOW_TTDX_LBA;
    uint32_t sectors = (CCFLOW_TTDX_LEN + 511) / 512;
    uint32_t done = 0;

    while (done < sectors) {
        uint32_t chunk = sectors - done;
        uint32_t cur = lba + done;
        unsigned i;
        int spin;

        if (chunk > 256)
            chunk = 256;
        /* wait for BSY to clear */
        for (spin = 0; spin < 1000000; spin++) {
            if (!(tinycplat_inb(0x1F7) & 0x80))
                break;
        }
        if (spin >= 1000000)
            return -1;
        tinycplat_outb(0x1F2, (uint8_t)(chunk == 256 ? 0 : chunk));
        tinycplat_outb(0x1F3, (uint8_t)(cur & 0xFF));
        tinycplat_outb(0x1F4, (uint8_t)((cur >> 8) & 0xFF));
        tinycplat_outb(0x1F5, (uint8_t)((cur >> 16) & 0xFF));
        tinycplat_outb(0x1F6, (uint8_t)(0xE0 | ((cur >> 24) & 0x0F)));
        tinycplat_outb(0x1F7, 0x20);    /* READ SECTORS */
        for (i = 0; i < chunk; i++) {
            uint16_t *w = (uint16_t *)(TTDX_BUF +
                                       (done + i) * 512);
            unsigned k;

            for (spin = 0; spin < 1000000; spin++) {
                uint8_t st = tinycplat_inb(0x1F7);

                if (st & 0x01)
                    return -2;
                if ((st & 0x88) == 0x08)
                    break;
            }
            if (spin >= 1000000)
                return -3;
            for (k = 0; k < 256; k++)
                w[k] = tinycplat_inw(0x1F0);
        }
        done += chunk;
    }
    return 0;
}

/* The flat environment's string functions: this tree's
 * tinycplat archive does not carry the mem* family (the
 * x86_64 sibling line adds it to tinycplat.c; until the
 * integration merges that, the payload provides them, as
 * the CoVE host driver does on its architecture). */
void *memcpy(void *dst, const void *src, unsigned long n)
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

void *memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = (unsigned char)c;
    return dst;
}

int memcmp(const void *a, const void *b, unsigned long n)
{
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    unsigned long i;

    for (i = 0; i < n; i++) {
        if (x[i] != y[i])
            return (int)x[i] - (int)y[i];
    }
    return 0;
}

static int fails;
#define CHECK(cond, n) do { \
    if (!(cond)) { \
        tinycplat_puts("CCFLOWTDX-FAIL " #n "\n"); \
        fails++; \
        return (n); \
    } \
} while (0)

#define IMG_HKID       0x2Au
#define IMG_MRTD_FIELD TINYCVIRT_TDX_FIELD_ID(17, 0x100)

static const struct tinyctdx_image_hdr *hdr(void)
{
    return (const struct tinyctdx_image_hdr *)TTDX_BUF;
}

static uint32_t layout_pages(void)
{
    uint32_t k = (uint32_t)((hdr()->kernel_len + 4095) / 4096);
    uint32_t r = (uint32_t)((hdr()->ramfs_len + 4095) / 4096);

    return k + r;
}

static void layout_page(uint32_t index, uint8_t out[4096])
{
    uint32_t kpages = (uint32_t)((hdr()->kernel_len + 4095) / 4096);
    uint32_t off, n, i;

    for (i = 0; i < 4096; i++)
        out[i] = 0;
    if (index < kpages) {
        off = index * 4096;
        n = (uint32_t)hdr()->kernel_len - off;
        if (n > 4096)
            n = 4096;
        memcpy(out, TTDX_BUF + hdr()->kernel_off + off, n);
    } else {
        off = (index - kpages) * 4096;
        n = (uint32_t)hdr()->ramfs_len - off;
        if (n > 4096)
            n = 4096;
        memcpy(out, TTDX_BUF + hdr()->ramfs_off + off, n);
    }
}

/* the mock module's MRTD fold (rig.h), recomputed from the
 * container: FNV-1a over the TD_PARAMS, then per layout
 * page its bytes and its GPA */
static void expected_mrtd(uint8_t out[48])
{
    uint64_t h = 1469598103934665603ull;
    uint8_t page[4096];
    uint32_t idx, total = layout_pages();
    unsigned i, k;

    for (i = 0; i < 1024; i++) {
        h ^= TTDX_BUF[hdr()->params_off + i];
        h *= 1099511628211ull;
    }
    for (idx = 0; idx < total; idx++) {
        uint64_t gpa = hdr()->base_gpa + (uint64_t)idx * 4096;

        layout_page(idx, page);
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

int main(void)
{
    struct tinycvirt_plat_info info;
    struct tinycvirt_svc_options opts;
    struct tinyctdx_params params;
    struct tinyctdx_status st;
    uint8_t expected_meas[TINYCTDX_MEASUREMENT_SIZE];
    uint8_t meas[TINYCTDX_MEASUREMENT_SIZE];
    uint32_t id = 0, n = 0, total;
    int rc;

    CHECK(ata_read_container() == 0, 1);
    CHECK(hdr()->magic == TINYCTDX_IMAGE_MAGIC, 1);
    CHECK(hdr()->version == 1, 2);
    total = layout_pages();
    CHECK(total > 0, 3);
    expected_mrtd(expected_meas);
    build_svc_image();
    tdxsvc_rig_add_image("ccflow.ttdx", TTDX_BUF, CCFLOW_TTDX_LEN);

    memset(&opts, 0, sizeof opts);
    opts.enable = 1;
    opts.image = svc_img;
    opts.image_size = sizeof svc_img;
    rc = tinycvirt_svc_enable(&opts);
    CHECK(rc == 0, 4);

    tdxsvc_rig_install_mock();
    tdxsvc_mock_reset();
    tdxsvc_mock_set_absent(0);
    tdxsvc_mock_set_mrtd_field(IMG_MRTD_FIELD);

    tinycvirt_plat_query(&info);
    CHECK(info.vendor == TINYCVIRT_VENDOR_INTEL, 5);

    /* the flow's steps, in the flow's order */
    memset(&params, 0, sizeof params);
    params.image = "ccflow.ttdx";
    params.hkid = IMG_HKID;
    rc = tinyctdx_create(&params, &id);
    CHECK(rc == 0 && id != 0, 10);
    rc = tinyctdx_status(id, &st);
    CHECK(rc == 0 && st.stage == TINYCTDX_STAGE_FEEDING
          && st.total_pages == total && st.pages_fed == 0, 11);

    while (st.pages_fed < total) {
        rc = tinyctdx_load(id, 32, &n);
        CHECK(rc == 0 && n > 0, 12);
        rc = tinyctdx_status(id, &st);
        CHECK(rc == 0, 13);
    }
    rc = tinyctdx_load(id, 32, &n);
    CHECK(rc == 0 && n == 0, 14);   /* past the end: feeds none */

    rc = tinyctdx_init(id, meas);
    CHECK(rc == 0, 15);
    CHECK(memcmp(meas, expected_meas, sizeof meas) == 0, 16);
    CHECK(memcmp(meas, tdxsvc_mock_mrtd, sizeof meas) == 0, 17);
    rc = tinyctdx_status(id, &st);
    CHECK(rc == 0 && st.stage == TINYCTDX_STAGE_LAUNCHED
          && st.pages_fed == total && st.has_measurement
          && memcmp(st.measurement, expected_meas, 48) == 0, 18);

    rc = tinyctdx_destroy(id);
    CHECK(rc == 0, 19);
    CHECK(tdxsvc_rig_opens == tdxsvc_rig_closes, 20);
    CHECK(tdxsvc_rig_opens == 1, 21);

    tinycplat_puts("CCFLOWTDX-OK\n");
    return 0;
}
