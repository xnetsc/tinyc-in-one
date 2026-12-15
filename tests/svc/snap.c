/* snap.c - acceptance payload for the service's two-stage
 * boot and snapshot management (tinycvirt-svc.h's snapshot
 * surface): the service Linux snapshots itself at this
 * program's call, and at every service boot the first
 * stage reports the recorded snapshot to this program,
 * whose decision callback chooses the full boot or the
 * restore.
 *
 * One binary serves every run of the suite; the run is
 * told apart by what the disk holds and what the callback
 * sees, and the program's flow is uniform:
 *
 *   - the callback prints every consultation
 *     (SNAP-DECIDE) with the information block it was
 *     given, and answers by a fixed policy: no snapshot
 *     recorded -> CONTINUE; a snapshot whose last_result
 *     names a refusal -> print SNAP-REFUSED with the code
 *     and CONTINUE; otherwise -> RESTORE (a snapshot with
 *     a bad header included - the refusal it earns is the
 *     named-error evidence);
 *   - a refusal the first stage returns also surfaces as
 *     tinycvirt_svc_enable's own return; the program
 *     records it and enables again, and the run's marker
 *     names the refusal (SNAP-HDRTAMPER-OK /
 *     SNAP-HASHTAMPER-OK / SNAP-XIMAGE-OK);
 *   - with a restore chosen and no refusal, the service
 *     comes back READY out of the snapshot: the program
 *     verifies the file it wrote before the snapshot is
 *     still served (SNAP-RESTORE-OK);
 *   - with no snapshot at the first boot, the program
 *     writes the file, takes the snapshot (SNAP-TAKEN),
 *     restarts the service into the restore
 *     (SNAP-RESTORE-OK), then restarts it once more with
 *     the policy forced to the full boot
 *     (SNAP-CONTINUE-OK).
 *
 * The options also offer the service 32 bytes of entropy,
 * so the suite can watch the daemon mix it in at the first
 * configuration and at the post-restore one alike.
 */
#include <stdio.h>
#include <errno.h>
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycvirt-svc.h"
#include "tinycsvc-peer.h"

/* the flat header set has no string.h (a named gap of
 * the freestanding set); the one helper this program
 * needs is written out here */
static int snap_memcmp(const void *a, const void *b,
                       unsigned n)
{
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    unsigned i;
    for (i = 0; i < n; i++)
        if (x[i] != y[i])
            return -1;
    return 0;
}

static int fail(int code)
{
    tinycplat_puts("SNAP-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

#define REQUIRE(cond, code) \
    do { if (!(cond)) return fail(code); } while (0)

static const char SNAP_TEXT[] = "SNAP-CONTENT-237\n";

static int g_chose_restore;
static int g_restore_refused;  /* a consultation after the
                                * restore was chosen carried
                                * a refusal: the restore did
                                * not happen */
static int g_refused;          /* a TINYCSVC_SNAP_E_* the
                                * enable returned, 0 = none */
static int g_force_continue;

static void put_u64(const char *tag, uint64_t v)
{
    tinycplat_puts(tag);
    tinycplat_print_hex(v);
}

static int decide(const struct tinycsvc_snap_info *info,
                  void *ctx)
{
    (void)ctx;
    tinycplat_puts("SNAP-DECIDE present=");
    tinycplat_print_dec(info->present);
    tinycplat_puts(" header_ok=");
    tinycplat_print_dec(info->header_ok);
    put_u64(" time=", info->time);
    put_u64(" size=", info->size);
    tinycplat_puts(" last=");
    tinycplat_print_dec(info->last_result);
    tinycplat_puts(" state=");
    tinycplat_print_dec(tinycvirt_svc_state());
    tinycplat_puts("\n");
    if (!info->present)
        return TINYCSVC_SNAP_DEC_CONTINUE;
    if (info->last_result != 0) {
        tinycplat_puts("SNAP-REFUSED ");
        tinycplat_print_dec(info->last_result);
        tinycplat_puts("\n");
        g_restore_refused = 1;
        return TINYCSVC_SNAP_DEC_CONTINUE;
    }
    if (g_force_continue)
        return TINYCSVC_SNAP_DEC_CONTINUE;
    g_chose_restore = 1;
    return TINYCSVC_SNAP_DEC_RESTORE;
}

static int snap_poll(int *last)
{
    int s = tinycvirt_svc_state();
    if (s != *last) {
        tinycplat_puts("SNAP-STATE ");
        tinycplat_print_dec(s);
        tinycplat_puts("\n");
        *last = s;
    }
    return s;
}

/* Wait out the service reboot this program just asked
 * for, in the two phases the request's own shape imposes.
 * The request is a ledger word the service's worker
 * consumes on its own cycle; until it does, the state
 * still reads READY - the readiness of the life that is
 * about to be replaced, reported truthfully by a contract
 * that names the current state and nothing more.  A wait
 * that accepts that READY as the reboot's completion
 * sends the next file call into the restart window,
 * where the framework fails it at once by name (the
 * header's gate contract), and the run dies on a check
 * the new life would have served.  So the first phase
 * watches for the departure - the state leaving READY as
 * the framework observes the announced restart - and the
 * second for the return, the new life's READY, which the
 * polls themselves drive through the boot decision and
 * the handshake (the state query's documented role).  The
 * departure cannot be missed by polling: leaving READY is
 * the framework's own bookkeeping, and a whole restart
 * cannot complete underneath a READY reading, because the
 * transient states advance one progress drive per poll
 * and no drive runs while the state reads READY.  The
 * peer suite's kernel-restart leg watches the same
 * sequence the same way.  Each phase keeps the suite's
 * standing iteration bound as its failure bound; what is
 * waited on is the state sequence, not the count. */
static int wait_ready(void)
{
    int i;
    int last = -1;
    for (i = 0; i < 400000; i++) {
        if (snap_poll(&last) != TINYCPLAT_STDIO_SVC_READY)
            break;
    }
    if (i >= 400000)
        return -1;
    for (i = 0; i < 400000; i++) {
        if (snap_poll(&last) == TINYCPLAT_STDIO_SVC_READY)
            return 0;
    }
    return -1;
}

static int check_snapfile(int code)
{
    FILE *f = fopen("/SNAPFILE.TXT", "r");
    char buf[64];
    unsigned n = 0;
    REQUIRE(f != NULL, code);
    while (n < sizeof buf) {
        int c = fgetc(f);
        if (c == EOF)
            break;
        buf[n++] = (char)c;
    }
    REQUIRE(fclose(f) == 0, code + 1);
    REQUIRE(n == sizeof SNAP_TEXT - 1
            && snap_memcmp(buf, SNAP_TEXT, n) == 0,
            code + 2);
    return 0;
}

int main(void)
{
    struct tinycvirt_svc_options opts;
    struct tinycsvc_snap_info info;
    static const unsigned char entropy[32] = {
        0x27, 0x03, 0x13, 0x77, 0xaa, 0x55, 0xc0, 0xff,
        0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, 0xfe,
        0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,
        0x5a, 0xa5, 0x3c, 0xc3, 0x96, 0x69, 0x0f, 0xf0
    };
    int rc, i;

    tinycplat_console_bringup(NULL);
    tinycplat_puts("SNAP-BOOT\n");

    for (i = 0; i < (int)sizeof opts; i++)
        ((char *)&opts)[i] = 0;
    opts.enable = 1;
    opts.on_snap_decide = decide;
    opts.entropy = entropy;
    opts.entropy_size = sizeof entropy;

    rc = tinycvirt_svc_enable(&opts);
    if (rc == TINYCSVC_SNAP_E_BADHDR
        || rc == TINYCSVC_SNAP_E_HASH
        || rc == TINYCSVC_SNAP_E_IMAGE) {
        /* the chosen restore was refused by name; the wait
         * is still open and the callback, consulted again
         * with the refusal in last_result, chooses the full
         * boot */
        g_refused = rc;
        tinycplat_puts("SNAP-ENABLE-REFUSED ");
        tinycplat_print_dec(rc);
        tinycplat_puts("\n");
        rc = tinycvirt_svc_enable(&opts);
    }
    REQUIRE(rc == 0, 20);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
            21);
    tinycvirt_svc_bind_stdio();

    if (g_refused == TINYCSVC_SNAP_E_BADHDR) {
        tinycplat_puts("SNAP-HDRTAMPER-OK\n");
        return 0;
    }
    if (g_refused == TINYCSVC_SNAP_E_HASH) {
        tinycplat_puts("SNAP-HASHTAMPER-OK\n");
        return 0;
    }
    if (g_refused == TINYCSVC_SNAP_E_IMAGE) {
        tinycplat_puts("SNAP-XIMAGE-OK\n");
        return 0;
    }

    if (g_chose_restore) {
        /* this life came out of the snapshot - unless a
         * refusal consultation says it did not */
        REQUIRE(!g_restore_refused, 31);
        rc = check_snapfile(30);
        if (rc)
            return rc;
        tinycplat_puts("SNAP-RESTORE-OK\n");
        return 0;
    }

    /* a fresh service with no snapshot: write the file,
     * take the snapshot, restart into the restore */
    {
        FILE *f = fopen("/SNAPFILE.TXT", "w");
        REQUIRE(f != NULL, 40);
        REQUIRE(fwrite(SNAP_TEXT, 1, sizeof SNAP_TEXT - 1, f)
                == sizeof SNAP_TEXT - 1, 41);
        REQUIRE(fclose(f) == 0, 42);
    }
    rc = tinycvirt_svc_snapshot_take(&info);
    REQUIRE(rc == 0, 43);
    REQUIRE(info.present == 1 && info.header_ok == 1
            && info.size > 0, 44);
    tinycplat_puts("SNAP-TAKEN");
    put_u64(" time=", info.time);
    put_u64(" size=", info.size);
    tinycplat_puts("\n");

    REQUIRE(tinycsvc_peer_request_reboot() == 0, 45);
    REQUIRE(wait_ready() == 0, 46);
    REQUIRE(g_chose_restore, 47);
    /* the file alone proves nothing (it sits on the disk
     * either way): the restore counts only if no refusal
     * consultation followed the choice */
    REQUIRE(!g_restore_refused, 48);
    rc = check_snapfile(50);
    if (rc)
        return rc;
    tinycplat_puts("SNAP-RESTORE-OK\n");

    /* and once more, this time the full boot by decision */
    g_force_continue = 1;
    g_chose_restore = 0;
    REQUIRE(tinycsvc_peer_request_reboot() == 0, 55);
    REQUIRE(wait_ready() == 0, 56);
    REQUIRE(!g_chose_restore, 57);
    rc = check_snapfile(60);
    if (rc)
        return rc;
    tinycplat_puts("SNAP-CONTINUE-OK\n");
    tinycplat_puts("SNAP-ALL-OK\n");
    return 0;
}
