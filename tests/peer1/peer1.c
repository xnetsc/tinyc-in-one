/* peer1.c - acceptance payload for the service
 * component's peer seat, second phase (tinycsvc-pipe.h):
 * the service Linux and this program share ONE CPU, as
 * co-kernel domains of the interrupt pipe.
 *
 * What this program does, in order:
 *
 *   1. reads the peer descriptor out of the boot
 *      handoff and the pipe page beside the ledger:
 *      the pipe is live and the service kernel's
 *      context is resumable - this program is running
 *      at all only because the service handed the
 *      processor over, which the counters in the page
 *      already show;
 *   2. enables the service and runs a channel leg: a
 *      file round trip on the service's FAT partition
 *      through the stdio spellings (the full channel
 *      chain is the unmodified 151 program's, run by
 *      this suite's other leg) - and a disable /
 *      re-enable cycle against the same daemon life;
 *   3. proves the co-residency in the open: it spins
 *      in pure arithmetic for three seconds of wall
 *      time, calling nothing - and the service's
 *      heartbeat, counted by the service's own worker
 *      on the service's own turns, advances across the
 *      spin, as do the pipe's hand-over counters.  The
 *      turns were taken from this program by its slice,
 *      not given by it;
 *   4. resource requests, as in the first phase: the
 *      service asks for the operator console over the
 *      ledger queue - the default handler forwards the
 *      first, a registered callback inspects and
 *      forwards the second;
 *   5. frame-pool lending, as in the first phase:
 *      claims by this side, then a service arena claim
 *      proved from here;
 *   6. the lifecycle leg: the service kernel is asked,
 *      through the ledger, to restart itself, and this
 *      program only watches - frozen for the duration,
 *      since its turns stop coming - until the fresh
 *      kernel's module re-arms the pipe, the session
 *      handshakes again, and the surface serves.
 *
 * There is no CPU migration leg: there is one CPU, and
 * it is already shared.  There is no network leg: the
 * harness gives this seat no NIC (the first phase's
 * suite covers the network chain on this same service
 * image family).
 */
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycvirt-svc.h"
#include "tinycsvc-peer.h"
#include "tinycsvc-pipe.h"

static int fail(int code)
{
    tinycplat_puts("PEER1-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

#define REQUIRE(cond, code) \
    do { if (!(cond)) return fail(code); } while (0)

static unsigned pat(unsigned i) { return (i * 7 + 3) & 0xFF; }

static int write_read_back(const char *path, unsigned n,
                           int code)
{
    static unsigned char buf[4096], back[4096];
    struct stat st;
    FILE *f;
    unsigned i;

    for (i = 0; i < n; i++)
        buf[i] = (unsigned char)pat(i);
    f = fopen(path, "w");
    REQUIRE(f != NULL, code);
    REQUIRE(fwrite(buf, 1, n, f) == n, code + 1);
    REQUIRE(fclose(f) == 0, code + 2);
    REQUIRE(stat(path, &st) == 0 && st.st_size == (long long)n,
            code + 3);
    f = fopen(path, "r");
    REQUIRE(f != NULL, code + 4);
    REQUIRE(fread(back, 1, n + 16, f) == n, code + 5);
    REQUIRE(fclose(f) == 0, code + 6);
    for (i = 0; i < n; i++)
        REQUIRE(back[i] == (unsigned char)pat(i), code + 7);
    return 0;
}

/* the resource-request callback, the first phase's:
 * inspect, note the marker, forward */
static unsigned rsrc_cb_count;
static int rsrc_cb_saw_marker;

static int rsrc_cb(struct tinycsvc_rsrc_req *req)
{
    static const char mark[] = "CALLBACK-MARKER";
    unsigned i, j;

    rsrc_cb_count++;
    if (req->op == TINYCSVC_RSRC_OP_CONSOLE_WRITE) {
        for (i = 0; i + sizeof(mark) - 1 <= req->len; i++) {
            for (j = 0; j < sizeof(mark) - 1; j++)
                if (req->text[i + j] != mark[j])
                    break;
            if (j == sizeof(mark) - 1)
                rsrc_cb_saw_marker = 1;
        }
    }
    return tinycsvc_peer_rsrc_forward(req);
}

int main(void)
{
    const struct tinycplat_peer_desc *desc;
    volatile struct tinycsvc_ledger *ledger;
    volatile struct tinycpipe_page *pipe;
    struct tinycvirt_svc_options opts;
    struct tinycvirt_svc_stats stats;
    uint64_t hb0, hb1, tk0, tf0;
    int rc, i;

    tinycplat_console_bringup(NULL);
    tinycplat_puts("PEER1-BOOT\n");

    /* phase 1: the partition, and the pipe we woke in */
    desc = tinycsvc_peer_desc();
    REQUIRE(desc != 0, 10);
    ledger = tinycsvc_peer_ledger();
    REQUIRE(ledger != 0, 11);
    printf("PEER1-DESC win=%llx pool=%llx/%llx\n",
           (unsigned long long)desc->window_pa,
           (unsigned long long)desc->pool_pa,
           (unsigned long long)desc->pool_size);
    tinycplat_puts("PEER1-DESC-OK\n");
    pipe = (volatile struct tinycpipe_page *)
        (unsigned long)(desc->ledger_pa + TINYCPIPE_PAGE_OFF);
    REQUIRE(pipe->magic == TINYCPIPE_MAGIC
            && pipe->version == TINYCPIPE_VERSION, 12);
    REQUIRE(pipe->state == TINYCPIPE_ST_LIVE, 13);
    REQUIRE(pipe->kern_valid && pipe->flat_valid, 14);
    printf("PEER1-PIPE hook=%llu to_flat=%llu to_kern=%llu "
           "ticks=%llu\n",
           (unsigned long long)pipe->stat_hook_taken,
           (unsigned long long)pipe->stat_to_flat,
           (unsigned long long)pipe->stat_to_kern,
           (unsigned long long)pipe->stat_flat_ticks);
    /* this program runs because the service handed the
     * processor over at least once */
    REQUIRE(pipe->stat_to_flat >= 1, 15);
    tinycplat_puts("PEER1-PIPE-OK\n");

    /* phase 2: the channel leg */
    for (i = 0; i < (int)sizeof opts; i++)
        ((char *)&opts)[i] = 0;
    opts.enable = 1;
    rc = tinycvirt_svc_enable(&opts);
    REQUIRE(rc == 0, 20);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
            21);
    printf("PEER1-READY caps=%x\n", tinycvirt_svc_capabilities());
    /* the seat's storage contract is the three
     * filesystems; the network bit rides on top of it
     * whenever the harness gives the service its NIC
     * (both legs of this suite attach one, and the
     * shared enable flow always configures it), so it
     * is not part of what this leg pins down */
    REQUIRE((tinycvirt_svc_capabilities()
             & (TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_FS_EXT4
                | TINYCSVC_CAP_FS_NTFS))
            == (TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_FS_EXT4
                | TINYCSVC_CAP_FS_NTFS), 22);
    tinycvirt_svc_bind_stdio();

    rc = write_read_back("/PEER1.TXT", 2000, 30);
    if (rc)
        return rc;
    tinycplat_puts("PEER1-FILE-OK\n");

    /* phase 2b: the disable / re-enable cycle on this
     * seat - disable tears down only this side (the
     * daemon is not stopped, not signalled, not
     * touched), so the re-enable adopts the same daemon
     * life's session again through the channel's
     * re-hello ask, and the surface serves */
    REQUIRE(tinycvirt_svc_disable() == 0, 23);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_CLOSED,
            24);
    rc = tinycvirt_svc_enable(&opts);
    REQUIRE(rc == 0, 25);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
            26);
    {
        FILE *f = fopen("/PEER1.TXT", "r");
        REQUIRE(f != NULL && fgetc(f) == (int)pat(0), 27);
        fclose(f);
    }
    tinycplat_puts("PEER1-REENABLE-OK\n");

    /* phase 3: co-residency, measured - three seconds
     * of pure arithmetic, no framework call, no wait;
     * the service's own worker counts its heartbeat on
     * the service's own turns throughout */
    hb0 = ledger->svc_heartbeat;
    tk0 = pipe->stat_to_kern;
    tf0 = pipe->stat_to_flat;
    {
        uint64_t f = tinycplat_cntfrq();
        uint64_t end = tinycplat_cntpct() + 3 * f;
        volatile unsigned long acc = 0;
        unsigned long k;

        for (k = 0; tinycplat_cntpct() < end; k++)
            acc += k * 2654435761ul;
        (void)acc;
    }
    hb1 = ledger->svc_heartbeat;
    printf("PEER1-CORES hb %llu -> %llu, to_kern +%llu, "
           "to_flat +%llu\n",
           (unsigned long long)hb0,
           (unsigned long long)hb1,
           (unsigned long long)(pipe->stat_to_kern - tk0),
           (unsigned long long)(pipe->stat_to_flat - tf0));
    REQUIRE(hb1 > hb0, 40);
    REQUIRE(pipe->stat_to_kern > tk0, 41);
    REQUIRE(pipe->stat_to_flat > tf0, 42);
    tinycplat_puts("PEER1-CORES-OK\n");

    /* phase 4: resource requests (the first phase's
     * protocol, two of its three verdicts) */
    {
        unsigned long tries;

        for (tries = 0; tries < 400000 && ledger->rsrc_defaulted < 1;
             tries++)
            (void)tinycvirt_svc_state();
        REQUIRE(ledger->rsrc_defaulted >= 1, 50);
        tinycplat_puts("PEER1-RSRC-DEFAULT-OK\n");

        tinycsvc_peer_on_resource(rsrc_cb);
        ledger->rsrc_phase = 1;
        for (tries = 0; tries < 400000
             && !(ledger->rsrc_svc_state >= 4 && rsrc_cb_count >= 1);
             tries++)
            (void)tinycvirt_svc_state();
        REQUIRE(ledger->rsrc_svc_state >= 4
                && ledger->rsrc_svc_last_status == TINYCSVC_RSRC_OK,
                51);
        REQUIRE(rsrc_cb_count >= 1 && rsrc_cb_saw_marker, 52);
        tinycplat_puts("PEER1-RSRC-CALLBACK-OK\n");

        tinycsvc_peer_on_resource(0);
        ledger->rsrc_phase = 3;
    }

    /* phase 5: frame-pool lending, both directions -
     * the first phase's leg, word for word in shape */
    {
        unsigned blocks[16], first;
        uint64_t block = desc->pool_block_size;

        rc = tinycsvc_peer_mem_claim(8, blocks);
        REQUIRE(rc == 0, 60);
        for (i = 0; i < 8; i++) {
            volatile uint8_t *p = (volatile uint8_t *)
                (unsigned long)(desc->pool_pa
                                + blocks[i] * block);
            p[0] = (uint8_t)(0xA0 + blocks[i]);
            p[block - 1] = (uint8_t)(0x50 + blocks[i]);
        }
        for (i = 0; i < 8; i++) {
            volatile uint8_t *p = (volatile uint8_t *)
                (unsigned long)(desc->pool_pa
                                + blocks[i] * block);
            REQUIRE(p[0] == (uint8_t)(0xA0 + blocks[i]), 61);
            REQUIRE(p[block - 1]
                    == (uint8_t)(0x50 + blocks[i]), 62);
        }
        rc = tinycsvc_peer_mem_release(blocks, 8);
        REQUIRE(rc == 0, 63);
        tinycplat_puts("PEER1-MEM-FLAT-OK\n");

        /* the service claims 32 MiB of arena - memory
         * outside its own partition entirely */
        rc = tinycsvc_peer_mem_svc_claim(16);
        REQUIRE(rc == 0, 64);
        REQUIRE(ledger->svc_arena_bytes == 16 * block, 65);
        first = ledger->svc_arena_first;
        {
            volatile uint8_t *p = (volatile uint8_t *)
                (unsigned long)(desc->pool_pa + first * block);
            /* the worker's pattern, read from this side:
             * page p of block b carries (b*7 + p*3 + 1) */
            REQUIRE(p[0] == (uint8_t)(first * 7 + 1), 66);
            REQUIRE(p[5 * 4096]
                    == (uint8_t)(first * 7 + 5 * 3 + 1), 67);
        }
        printf("PEER1-MEM-SVC bytes=%llu first=%u\n",
               (unsigned long long)ledger->svc_arena_bytes,
               first);
        rc = tinycsvc_peer_mem_svc_release();
        REQUIRE(rc == 0, 68);
        REQUIRE(ledger->svc_arena_bytes == 0, 69);
        tinycplat_puts("PEER1-MEM-OK\n");
    }

    /* phase 6: the service kernel restarts itself; this
     * side only watches (and is frozen while it does) */
    {
        long iter;
        int saw_reset = 0;

        rc = tinycsvc_peer_request_reboot();
        REQUIRE(rc == 0, 70);
        for (iter = 0; iter < 20000 && !saw_reset; iter++) {
            FILE *f;
            errno = 0;
            f = fopen("/HELLO.TXT", "r");
            if (!f && errno == ECONNRESET)
                saw_reset = 1;
            else if (f)
                fclose(f);
        }
        REQUIRE(saw_reset, 71);
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_RESTARTING, 72);
        tinycplat_puts("PEER1-KEXEC-RESTARTING\n");
        errno = 0;
        REQUIRE(fopen("/HELLO.TXT", "r") == NULL
                && errno == ENOTCONN, 73);
        tinycplat_puts("PEER1-KEXEC-ENOTCONN\n");
        for (iter = 0; iter < 60000; iter++)
            if (tinycvirt_svc_state()
                    == TINYCPLAT_STDIO_SVC_READY)
                break;
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_READY, 74);
        {
            FILE *f = fopen("/HELLO.TXT", "r");
            REQUIRE(f != NULL && fgetc(f) == 'H', 75);
            fclose(f);
        }
        tinycplat_puts("PEER1-KEXEC-BACK-OK\n");
    }

    /* phase 7: the pipe's own counters, in the open */
    tinycvirt_svc_stats(&stats);
    printf("PIPE-STATS hook=%llu to_flat=%llu "
           "to_kern=%llu ticks=%llu bells_in=%llu "
           "requests=%llu restarts=%llu\n",
           (unsigned long long)pipe->stat_hook_taken,
           (unsigned long long)pipe->stat_to_flat,
           (unsigned long long)pipe->stat_to_kern,
           (unsigned long long)pipe->stat_flat_ticks,
           (unsigned long long)stats.exits,
           (unsigned long long)stats.requests,
           (unsigned long long)stats.restarts);
    REQUIRE(pipe->stat_hook_taken > 0
            && pipe->stat_to_flat > 0
            && pipe->stat_to_kern > 0, 80);
    REQUIRE(stats.requests > 0 && stats.doorbells > 0, 81);
    REQUIRE(!tinycvirt_supported(), 82);
    tinycplat_puts("PEER1-NOVM-OK\n");

    tinycplat_puts("PEER1-ALL-OK\n");
    return 0;
}
