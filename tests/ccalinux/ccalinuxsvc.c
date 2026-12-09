/* ccalinuxsvc.c - round 194: the round-188 Linux realm
 * boot, driven through the CCA assistant face
 * (tinyccca.h).  A flat program under the real TF-A /
 * TF-RMM chain (the round-165 chair), with the service
 * channel enabled against the ccasvc rig's double of the
 * service machine (tests/ccasvc/rig.c) and the shipped
 * custody core.
 *
 * The launch the round-188 payload had to build by hand
 * through the layer-1 face is stated here the way a
 * program using this face states it: enable the service,
 * create a session on the named image with the entry
 * state the arm64 boot protocol needs (entry at the
 * image base, the device tree's address in x0), load the
 * image in batches, init.  The face's standard run
 * disposition does not carry a Linux guest's device
 * exits, so the run itself is driven through the realm
 * object the face lends (tinyccca_realm) and the layer-1
 * face - the two-layer interleave the assistant face's
 * header provides for - with the device emulation and
 * the run loop shared with the other legs
 * (ccalinux-guest.h).  Destroy ends the session, and a
 * second full launch on the same pool proves the pool
 * came back whole.
 *
 * Exit is PSCI SYSTEM_OFF through TF-A.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinyccca.h"
#include "tinycvirt-svc.h"
#include "rig.h"

#define CCA_PFX "CCALINUXSVC"
#include "ccalinux-guest.h"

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

/* ---------------------------------------------------------- */
/* A stand-in service image for the client's enable: header  */
/* only - the rig's machine double does not read the rest    */
/* (the ccasvc acceptance payload's shape).                  */
/* ---------------------------------------------------------- */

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

/* One full launch on the pool: create with the boot
 * protocol's entry state, feed every page, init.  On
 * success the session is ACTIVE and *id_out holds it. */
static int launch(uint32_t *id_out)
{
    struct tinyccca_params params;
    struct tinyccca_status cst;
    uint32_t fed = 0, n = 0;
    int rc;

    memset(&params, 0, sizeof params);
    params.image = "linux.img";
    params.entry_pc = 0; /* the image base */
    params.entry_gprs[0] = DTB_IPA; /* x0: the device
                                       tree's address */
    params.pool_base = POOL_FACE;
    params.pool_size = POOL_FACE_SIZE;
    rc = tinyccca_create(&params, id_out);
    if (rc != 0) {
        putx("CCALINUXSVC-FAIL create rc=", (uint64_t)rc);
        return rc;
    }
    rc = tinyccca_status(*id_out, &cst);
    check(rc == 0 && cst.stage == TINYCCCA_STAGE_FEEDING &&
          cst.total_pages == RAM_PAGES,
          "status after create: FEEDING, image pages owed");
    while (fed < RAM_PAGES) {
        rc = tinyccca_load(*id_out, TINYCCCA_BATCH_MAX, &n);
        if (rc != 0) {
            putx("CCALINUXSVC-FAIL load rc=", (uint64_t)rc);
            return rc;
        }
        if (n == 0)
            break;
        fed += n;
    }
    check(fed == RAM_PAGES, "every image page fed");
    rc = tinyccca_status(*id_out, &cst);
    check(rc == 0 && cst.pages_fed == RAM_PAGES,
          "status after load: all pages fed");
    rc = tinyccca_init(*id_out);
    if (rc != 0) {
        putx("CCALINUXSVC-FAIL init rc=", (uint64_t)rc);
        return rc;
    }
    rc = tinyccca_status(*id_out, &cst);
    check(rc == 0 && cst.stage == TINYCCCA_STAGE_ACTIVE,
          "status after init: ACTIVE");
    check(tinyccca_realm(*id_out) != 0,
          "the session lends its realm object");
    return 0;
}

int main(void)
{
    static unsigned char run_raw[0x4000];
    struct tinycsec_rmi_rec_run *run =
        (struct tinycsec_rmi_rec_run *)
        (((uint64_t)run_raw + 0xfff) & ~0xfffull);
    struct tinycvirt_svc_options opts;
    struct tinycsec_realm *realm;
    struct exit_stats st;
    uint32_t id = 0;
    int rc;

    tinycplat_console_bringup(0);
    tinycplat_puts("CCALINUXSVC-BOOT host under TF-A, "
                   "RMM resident\n");

    compose_image();
    ccasvc_rig_add_image("linux.img",
                         (const uint8_t *)IMG_BUF, RAM_SIZE);

    build_svc_image();
    memset(&opts, 0, sizeof opts);
    opts.enable = 1;
    opts.image = svc_img;
    opts.image_size = sizeof svc_img;
    rc = tinycvirt_svc_enable(&opts);
    check(rc == 0, "service channel enables");
    check(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
          "service channel reaches READY");

    rc = launch(&id);
    check(rc == 0, "assistant launch completes");
    if (rc == 0 && !failures)
        tinycplat_puts("CCALINUXSVC-CREATE-OK\n"
                       "CCALINUXSVC-LOAD-OK\n"
                       "CCALINUXSVC-INIT-OK\n");

    realm = tinyccca_realm(id);
    if (realm) {
        check(s2_audit(realm->rd, POOL_FACE) == 0,
              "stage-2 audit clean");
        rc = drive_guest(run, &st, realm->rd, realm->rec);
        check(rc == 0, "realm run completes");
        putx("CCALINUXSVC end_fid=", (uint64_t)st.end_fid);
        check(st.end_fid == 0x84000008,
              "realm ended by its own SYSTEM_OFF");
        tinycplat_puts("CCALINUXSVC-EXITS enters=");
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
        if (rc == 0 && !failures)
            tinycplat_puts("CCALINUXSVC-RUN-OK\n");
    }

    rc = tinyccca_destroy(id);
    check(rc == 0, "assistant destroy succeeds");
    check(tinyccca_realm(id) == 0,
          "the realm loan ends with the session");
    check(ccasvc_rig_opens == 1 && ccasvc_rig_closes == 1,
          "component opens and closes balance");
    if (rc == 0 && !failures)
        tinycplat_puts("CCALINUXSVC-DESTROY-OK\n");

    /* The pool came back whole: a second session on the
     * same pool runs the full launch sequence again. */
    rc = launch(&id);
    check(rc == 0, "second launch on the reclaimed pool");
    rc = tinyccca_destroy(id);
    check(rc == 0, "second destroy succeeds");
    check(ccasvc_rig_opens == 2 && ccasvc_rig_closes == 2,
          "component opens and closes balance, twice");
    if (rc == 0 && !failures)
        tinycplat_puts("CCALINUXSVC-RECLAIM-OK\n");

    if (!failures)
        tinycplat_puts("CCALINUXSVC-OK\n");
    system_off();
    return 0;
}
