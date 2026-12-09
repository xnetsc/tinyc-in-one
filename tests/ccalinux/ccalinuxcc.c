/* ccalinuxcc.c - round 194: the round-188 Linux realm
 * boot, driven through the confidential-computing
 * convenience layer (tinycplat-cc.h).  A flat program
 * under the real TF-A / TF-RMM chain (the round-165
 * chair); no service machine is involved on this leg -
 * the image is the caller's own memory.
 *
 * The launch is stated the way a program using this face
 * states it: detect, then load an image whose entry
 * state the arm64 boot protocol needs (entry at the
 * image base, the device tree's address in entry_gprs[0]
 * - the field round 194 added beside the entry field).
 * The face's standard run disposition does not carry a
 * Linux guest's device exits, so the run itself is
 * driven through the realm object the loaded handle
 * carries, over the layer-1 face - the interleave the
 * handle's shape provides for - with the device
 * emulation and the run loop shared with the other legs
 * (ccalinux-guest.h).  Destroy tears the realm down, and
 * a second load on the same pool proves the pool came
 * back whole.
 *
 * Exit is PSCI SYSTEM_OFF through TF-A.
 */
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycsec.h"
#include "tinycplat-cc.h"

#define CCA_PFX "CCALINUXCC"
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

/* One full launch on the pool: an image record stating
 * the boot protocol's entry state, loaded into the
 * caller's handle. */
static int launch(struct tinycplat_cc *cc)
{
    struct tinycplat_cc_image img;
    struct tinycplat_cc_options opts;
    int rc;

    memset(&img, 0, sizeof img);
    img.primary = (const uint8_t *)IMG_BUF;
    img.primary_len = RAM_SIZE;
    img.mem_size = RAM_SIZE;
    img.entry = 0; /* the image base */
    img.entry_gprs[0] = DTB_IPA; /* x0: the device
                                    tree's address */
    memset(&opts, 0, sizeof opts);
    opts.pool_base = POOL_FACE;
    opts.pool_size = POOL_FACE_SIZE;
    rc = tinycplat_cc_load(&img, &opts, cc);
    if (rc != 0) {
        putx("CCALINUXCC-FAIL load rc=", (uint64_t)rc);
        putx("CCALINUXCC-FAIL load last_error=",
             (uint64_t)cc->last_error);
        return rc;
    }
    check(cc->loaded, "handle reports loaded");
    check(cc->realm.stage == TINYCSEC_REALM_ACTIVE,
          "realm active after load");
    return 0;
}

int main(void)
{
    static struct tinycplat_cc cc;
    static struct tinycplat_cc cc2;
    static unsigned char run_raw[0x4000];
    struct tinycsec_rmi_rec_run *run =
        (struct tinycsec_rmi_rec_run *)
        (((uint64_t)run_raw + 0xfff) & ~0xfffull);
    struct tinycplat_cc_status dst;
    struct exit_stats st;
    int rc;

    tinycplat_console_bringup(0);
    tinycplat_puts("CCALINUXCC-BOOT host under TF-A, "
                   "RMM resident\n");

    compose_image();

    rc = tinycplat_cc_detect(&dst);
    check(rc == 0 && dst.tech == TINYCPLAT_CC_CCA &&
          dst.can_run,
          "detect selects CCA and reports it runnable");
    if (!failures)
        tinycplat_puts("CCALINUXCC-DETECT-OK\n");

    rc = launch(&cc);
    check(rc == 0, "convenience-layer launch completes");
    if (rc == 0 && !failures)
        tinycplat_puts("CCALINUXCC-LOAD-OK\n");

    if (rc == 0) {
        check(s2_audit(cc.realm.rd, POOL_FACE) == 0,
              "stage-2 audit clean");
        rc = drive_guest(run, &st, cc.realm.rd,
                         cc.realm.rec);
        check(rc == 0, "realm run completes");
        putx("CCALINUXCC end_fid=", (uint64_t)st.end_fid);
        check(st.end_fid == 0x84000008,
              "realm ended by its own SYSTEM_OFF");
        tinycplat_puts("CCALINUXCC-EXITS enters=");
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
            tinycplat_puts("CCALINUXCC-RUN-OK\n");
    }

    rc = tinycplat_cc_destroy(&cc);
    check(rc == 0, "convenience-layer destroy succeeds");
    check(!cc.loaded, "handle reports unloaded");
    if (rc == 0 && !failures)
        tinycplat_puts("CCALINUXCC-DESTROY-OK\n");

    /* The pool came back whole: a second handle loads
     * the same image on the same pool and destroys it. */
    rc = launch(&cc2);
    check(rc == 0, "second load on the reclaimed pool");
    rc = tinycplat_cc_destroy(&cc2);
    check(rc == 0, "second destroy succeeds");
    check(!cc2.loaded, "second handle reports unloaded");
    if (rc == 0 && !failures)
        tinycplat_puts("CCALINUXCC-RECLAIM-OK\n");

    if (!failures)
        tinycplat_puts("CCALINUXCC-OK\n");
    system_off();
    return 0;
}
