/* peer.c - acceptance payload for the service component's
 * peer seat (tinycsvc-peer.h): the service Linux runs
 * beside this program on its own CPUs, started by the
 * entry stub's partition, not by anything in this program.
 *
 * What this program does, in order:
 *
 *   1. reads the peer descriptor out of the boot handoff -
 *      the partition it booted into;
 *   2. enables the service and runs the channel legs: a
 *      file round trip on the service's FAT partition
 *      through the stdio spellings, and DNS / TCP / UDP
 *      against the harness's host peer; phase 2S also
 *      drives the CoVE assistant's custody intents
 *      (create / fetch / close) through the daemon's relay
 *      to the CoVE component and checks the component's
 *      own answers;
 *   3. migrates the shared CPU: the service onlines it and
 *      its work counter climbs; the service offlines it and
 *      frees it; this program starts it under its own
 *      worker loop and its counter climbs; it gives the
 *      CPU back and the service's counter resumes from
 *      where it stopped - work is never lost in a
 *      handover, it only changes which side counts it;
 *   4. lends frame-pool memory: claims blocks itself and
 *      proves them; has the service claim a larger arena
 *      than its whole partition's spare and prove it from
 *      its side, then reads the service's pattern from
 *      here; the service releases, and this program claims
 *      the same blocks again;
 *   5. the lifecycle legs: the daemon is killed through
 *      its test trigger with a request in flight (the
 *      nested seat's leg, unchanged), then the service
 *      kernel is asked - through the ledger, as a request -
 *      to restart itself, and this program only watches:
 *      the in-flight call fails, the gate fails new calls,
 *      the state reads RESTARTING, and when the service's
 *      fresh copy handshakes, the surface serves again.
 *      Nothing in this program can restart it: there is no
 *      VM here to reset (phase 6 asserts the virtualization
 *      surface itself reports this machine has no
 *      hypervisor seat for this program at all).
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

/* The framework's internal intent round trip and data-area
 * access (tinycvirt-svc-int.h - not a public surface, so
 * declared here): the one serialized channel crossing the
 * shipped assistant faces themselves ride.  Phase 2S drives
 * it at the descriptor level because the manager half of
 * the CoVE face (the TSM) does not exist on this seat; the
 * custody half it exercises is exactly these intents. */
int tinycvirt_svc_call_raw(struct tinycsvc_desc *req,
                           struct tinycsvc_desc *cmp);
void tinycvirt_svc_data_read(uint8_t *dst, uint32_t off,
                             uint32_t n);

static int fail(int code)
{
    tinycplat_puts("PEER-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

#define REQUIRE(cond, code) \
    do { if (!(cond)) return fail(code); } while (0)

static unsigned pat(unsigned i) { return (i * 7 + 3) & 0xFF; }

#define HOST_IP_BE 0x0202000Au

static void spin(unsigned long n)
{
    volatile unsigned long i;
    for (i = 0; i < n; i++)
        ;
}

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

/* the resource-request callback the acceptance registers:
 * mode 1 inspects the request and calls the framework's
 * forward itself; mode 2 refuses it with the named
 * verdict */
static int rsrc_mode;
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
    if (rsrc_mode == 2)
        return TINYCSVC_RSRC_E_REJECTED;
    return tinycsvc_peer_rsrc_forward(req);
}

int main(void)
{
    const struct tinycplat_peer_desc *desc;
    volatile struct tinycsvc_ledger *ledger;
    struct tinycvirt_svc_options opts;
    struct tinycvirt_svc_stats stats;
    unsigned idx;
    int rc, i;

    tinycplat_console_bringup(NULL);
    tinycplat_puts("PEER-BOOT\n");

    /* phase 1: the partition we booted into */
    desc = tinycsvc_peer_desc();
    REQUIRE(desc != 0, 10);
    ledger = tinycsvc_peer_ledger();
    REQUIRE(ledger != 0, 11);
    idx = desc->migratable_idx;
    printf("PEER-DESC win=%llx pool=%llx/%llx svc_cpus=%x "
           "flat_cpus=%x mig=%u\n",
           (unsigned long long)desc->window_pa,
           (unsigned long long)desc->pool_pa,
           (unsigned long long)desc->pool_size,
           desc->svc_cpu_mask, desc->flat_cpu_mask, idx);
    tinycplat_puts("PEER-DESC-OK\n");

    /* phase 2: the channel legs */
    for (i = 0; i < (int)sizeof opts; i++)
        ((char *)&opts)[i] = 0;
    opts.enable = 1;
    opts.dns_ip = HOST_IP_BE;
    opts.dns_port = 41053;
    rc = tinycvirt_svc_enable(&opts);
    REQUIRE(rc == 0, 20);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
            21);
    printf("PEER-READY caps=%x\n", tinycvirt_svc_capabilities());
    REQUIRE(tinycvirt_svc_capabilities()
            == (TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_FS_EXT4
                | TINYCSVC_CAP_FS_NTFS | TINYCSVC_CAP_NET), 22);
    tinycvirt_svc_bind_stdio();

    rc = write_read_back("/PEER.TXT", 2000, 30);
    if (rc)
        return rc;
    tinycplat_puts("PEER-FILE-OK\n");

    {
        uint32_t ip = 0;
        struct tinycvirt_svc_sock s;
        static unsigned char buf[1024], back[1024];

        /* DNS and UDP ride host UDP sockets on the
         * harness side; where the sandbox forbids host
         * UDP outright (round 160 finding: sendto EPERM
         * on every destination) those two legs cannot be
         * exercised here and are reported as their own
         * markers instead of failing the TCP leg. */
        rc = tinycvirt_svc_dns_resolve("svc.test", &ip);
        if (rc == 0 && ip == HOST_IP_BE)
            tinycplat_puts("PEER-DNS-OK\n");
        else {
            tinycplat_puts("PEER-DNS-SKIP\n");
            ip = HOST_IP_BE;
        }
        for (i = 0; i < 1024; i++)
            buf[i] = (unsigned char)pat((unsigned)i);
        REQUIRE(tinycvirt_svc_sock_open(0, &s) == 0, 41);
        REQUIRE(tinycvirt_svc_sock_connect(&s, ip, 41001) == 0,
                42);
        REQUIRE(tinycvirt_svc_sock_send(&s, buf, 1024) == 1024,
                43);
        {
            long got = 0;
            while (got < 1024) {
                long n = tinycvirt_svc_sock_recv(
                    &s, back + got, 1024 - (unsigned long)got);
                REQUIRE(n > 0, 44);
                got += n;
            }
        }
        for (i = 0; i < 1024; i++)
            REQUIRE(back[i] == buf[i], 45);
        REQUIRE(tinycvirt_svc_sock_close(&s) == 0, 46);

        tinycplat_puts("PEER-NET-OK\n");

        for (i = 0; i < 256; i++)
            buf[i] = (unsigned char)pat((unsigned)i + 9);
        if (tinycvirt_svc_sock_open(1, &s) == 0
            && tinycvirt_svc_sock_connect(&s, ip, 41002) == 0
            && tinycvirt_svc_sock_send(&s, buf, 256) == 256
            && tinycvirt_svc_sock_recv(&s, back, 256) == 256) {
            int udp_ok = 1;
            for (i = 0; i < 256; i++)
                if (back[i] != buf[i])
                    udp_ok = 0;
            (void)tinycvirt_svc_sock_close(&s);
            REQUIRE(udp_ok, 51);
            tinycplat_puts("PEER-UDP-OK\n");
        } else {
            tinycplat_puts("PEER-UDP-SKIP\n");
        }
    }

    /* phase 2R: resource requests - ownership is not a
     * wall.  The service side asks for the operator
     * console (which it does not own) over the ledger
     * queue; every request gets a definite answer. */
    {
        unsigned long tries;

        /* no callback registered yet: the framework's
         * default handler forwards the service's
         * console write to the flat side's console */
        for (tries = 0; tries < 400000 && ledger->rsrc_defaulted < 1;
             tries++)
            (void)tinycvirt_svc_state();
        REQUIRE(ledger->rsrc_defaulted >= 1, 120);
        tinycplat_puts("PEER-RSRC-DEFAULT-OK\n");

        /* a registered callback receives the request,
         * inspects it, and calls the forward itself */
        rsrc_mode = 1;
        tinycsvc_peer_on_resource(rsrc_cb);
        ledger->rsrc_phase = 1;
        for (tries = 0; tries < 400000
             && !(ledger->rsrc_svc_state >= 4 && rsrc_cb_count >= 1);
             tries++)
            (void)tinycvirt_svc_state();
        REQUIRE(ledger->rsrc_svc_state >= 4
                && ledger->rsrc_svc_last_status == TINYCSVC_RSRC_OK,
                121);
        REQUIRE(rsrc_cb_count >= 1 && rsrc_cb_saw_marker, 122);
        tinycplat_puts("PEER-RSRC-CALLBACK-OK\n");

        /* the callback refuses: the service side receives
         * the named verdict and nothing reaches the
         * console */
        rsrc_mode = 2;
        ledger->rsrc_phase = 2;
        for (tries = 0; tries < 400000 && ledger->rsrc_svc_state < 6;
             tries++)
            (void)tinycvirt_svc_state();
        REQUIRE(ledger->rsrc_svc_state >= 6
                && ledger->rsrc_svc_last_status
                       == TINYCSVC_RSRC_E_REJECTED, 123);
        tinycplat_puts("PEER-RSRC-REJECT-OK\n");

        tinycsvc_peer_on_resource(0);
        ledger->rsrc_phase = 3;
    }

    /* phase 3: the shared CPU changes sides, work unbroken */
    {
        uint64_t w1, w2, w3, f1, f2;

        REQUIRE(ledger->cpu_owner[idx]
                == TINYCSVC_PEER_OWNER_SVC, 60);
        rc = tinycsvc_peer_cpu_svc_online(idx);
        REQUIRE(rc == 0, 61);
        w1 = tinycsvc_peer_cpu_work(idx, 1);
        spin(3000000);
        w2 = tinycsvc_peer_cpu_work(idx, 1);
        REQUIRE(w2 > w1, 62);
        printf("PEER-CPU-SVC work %llu -> %llu\n",
               (unsigned long long)w1, (unsigned long long)w2);

        rc = tinycsvc_peer_cpu_svc_offline(idx);
        REQUIRE(rc == 0, 63);
        REQUIRE(ledger->cpu_owner[idx]
                == TINYCSVC_PEER_OWNER_FREE, 64);

        rc = tinycsvc_peer_cpu_flat_start(idx);
        REQUIRE(rc == 0, 65);
        f1 = tinycsvc_peer_cpu_work(idx, 0);
        spin(3000000);
        f2 = tinycsvc_peer_cpu_work(idx, 0);
        REQUIRE(f2 > f1, 66);
        printf("PEER-CPU-FLAT work %llu -> %llu\n",
               (unsigned long long)f1, (unsigned long long)f2);

        rc = tinycsvc_peer_cpu_flat_stop(idx);
        REQUIRE(rc == 0, 67);
        rc = tinycsvc_peer_cpu_svc_online(idx);
        REQUIRE(rc == 0, 68);
        spin(3000000);
        w3 = tinycsvc_peer_cpu_work(idx, 1);
        REQUIRE(w3 > w2, 69);
        printf("PEER-CPU-BACK work %llu (was %llu)\n",
               (unsigned long long)w3, (unsigned long long)w2);
        tinycplat_puts("PEER-CPU-OK\n");
    }

    /* phase 4: frame-pool lending, both directions */
    {
        unsigned blocks[16], first;
        uint64_t block = desc->pool_block_size;

        rc = tinycsvc_peer_mem_claim(8, blocks);
        REQUIRE(rc == 0, 70);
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
            REQUIRE(p[0] == (uint8_t)(0xA0 + blocks[i]), 71);
            REQUIRE(p[block - 1]
                    == (uint8_t)(0x50 + blocks[i]), 72);
        }
        rc = tinycsvc_peer_mem_release(blocks, 8);
        REQUIRE(rc == 0, 73);
        tinycplat_puts("PEER-MEM-FLAT-OK\n");

        /* the service claims 32 MiB of arena - memory
         * outside its own partition entirely */
        rc = tinycsvc_peer_mem_svc_claim(16);
        REQUIRE(rc == 0, 74);
        REQUIRE(ledger->svc_arena_bytes == 16 * block, 75);
        first = ledger->svc_arena_first;
        {
            volatile uint8_t *p = (volatile uint8_t *)
                (unsigned long)(desc->pool_pa + first * block);
            /* the worker's pattern, read from this side:
             * page p of block b carries (b*7 + p*3 + 1) */
            REQUIRE(p[0] == (uint8_t)(first * 7 + 1), 76);
            REQUIRE(p[5 * 4096]
                    == (uint8_t)(first * 7 + 5 * 3 + 1), 77);
        }
        printf("PEER-MEM-SVC bytes=%llu first=%u\n",
               (unsigned long long)ledger->svc_arena_bytes,
               first);
        rc = tinycsvc_peer_mem_svc_release();
        REQUIRE(rc == 0, 78);
        REQUIRE(ledger->svc_arena_bytes == 0, 79);

        /* and the same blocks are the flat side's again */
        rc = tinycsvc_peer_mem_claim(16, blocks);
        REQUIRE(rc == 0, 80);
        {
            int found = 0;
            for (i = 0; i < 16; i++)
                if (blocks[i] == first)
                    found = 1;
            REQUIRE(found, 81);
        }
        rc = tinycsvc_peer_mem_release(blocks, 16);
        REQUIRE(rc == 0, 82);
        tinycplat_puts("PEER-MEM-OK\n");
    }

    /* phase 2S: the CoVE assistant's custody intents.  The
     * TSM does not exist on this seat, so the custody half
     * of the CoVE face - create, fetch, close - is driven
     * at the descriptor level: the daemon is to forward
     * each intent to the CoVE component (coved) over its
     * relay socket and return the component's answer as
     * the completion.  The checks are the component's own
     * contract, so a daemon that dropped the intent into
     * its default case or answered it itself cannot pass:
     * a missing image must draw the component opener's
     * -ENOENT (the default case answers -EINVAL), a closed
     * handle the component's -EBADF, and the create answer
     * and fetch batch must be the component's own reading
     * of the container written here, byte for byte.  The
     * path is the service-side path as the component opens
     * it - the convention the CoVE face has always used
     * (the covepeer seat's "/guest.tcov" is the same
     * shape); the file itself is placed through the
     * channel's stdio onto the FAT volume both sides see. */
    {
        static unsigned char img[4096 + 5000];
        static unsigned char raw[TINYCOVE_BATCH_DATA_OFF
                                 + 2 * 4096];
        struct tinycove_image_hdr *hdr =
            (struct tinycove_image_hdr *)img;
        struct tinycsvc_desc req, cmp;
        struct tinycove_batch *batch =
            (struct tinycove_batch *)raw;
        uint64_t handle;
        unsigned i, j;
        int rc;
        FILE *f;

        for (i = 0; i < sizeof img; i++)
            img[i] = 0;
        hdr->magic = TINYCOVE_IMAGE_MAGIC;
        hdr->version = 1;
        hdr->guest_base = 0x10000000ull;
        hdr->entry = 0x10000000ull;
        hdr->entry_arg = 0;
        hdr->file_len = 5000;
        hdr->footprint_len = 8192;
        hdr->region_pages = 0;
        for (i = 0; i < 5000; i++)
            img[4096 + i] = (unsigned char)pat(i);
        f = fopen("/TVMIMG.BIN", "w");
        REQUIRE(f != NULL, 130);
        REQUIRE(fwrite(img, 1, sizeof img, f) == sizeof img,
                131);
        REQUIRE(fclose(f) == 0, 132);

        for (i = 0; i < sizeof req; i++)
            ((char *)&req)[i] = 0;
        req.op = TINYCSVC_OP_COVE_CREATE;
        for (i = 0; "/fat/NOSUCH.BIN"[i]; i++)
            req.path[i] = "/fat/NOSUCH.BIN"[i];
        rc = tinycvirt_svc_call_raw(&req, &cmp);
        printf("PEER-COVE-NEG rc=%d\n", rc);
        REQUIRE(rc == -2 /* ENOENT */, 133);

        for (i = 0; i < sizeof req; i++)
            ((char *)&req)[i] = 0;
        req.op = TINYCSVC_OP_COVE_CREATE;
        for (i = 0; "/fat/TVMIMG.BIN"[i]; i++)
            req.path[i] = "/fat/TVMIMG.BIN"[i];
        rc = tinycvirt_svc_call_raw(&req, &cmp);
        REQUIRE(rc == 0, 134);
        REQUIRE(cmp.handle != 0, 135);
        REQUIRE(cmp.aux == 2, 136);
        REQUIRE(cmp.length == sizeof(struct tinycove_image_hdr),
                137);
        handle = cmp.handle;
        tinycvirt_svc_data_read(raw, 0,
                                sizeof(struct tinycove_image_hdr));
        for (i = 0; i < sizeof(struct tinycove_image_hdr); i++)
            REQUIRE(raw[i] == img[i], 138);

        for (i = 0; i < sizeof req; i++)
            ((char *)&req)[i] = 0;
        req.op = TINYCSVC_OP_COVE_FETCH;
        req.handle = handle;
        req.aux = 2;
        rc = tinycvirt_svc_call_raw(&req, &cmp);
        REQUIRE(rc == 0, 139);
        REQUIRE(cmp.length == TINYCOVE_BATCH_DATA_OFF
                + 2 * 4096, 140);
        REQUIRE((cmp.flags & TINYCSVC_F_COVE_DONE) != 0, 141);
        tinycvirt_svc_data_read(raw, 0, sizeof raw);
        REQUIRE(batch->count == 2, 142);
        REQUIRE(batch->pages[0].gpa == 0x10000000ull, 143);
        REQUIRE(batch->pages[1].gpa == 0x10001000ull, 143);
        REQUIRE(batch->pages[0].type == TINYCOVE_PAGE_MEASURED,
                144);
        REQUIRE(batch->pages[1].type == TINYCOVE_PAGE_MEASURED,
                144);
        for (i = 0; i < 2; i++)
            for (j = 0; j < 4096; j++) {
                unsigned off = i * 4096 + j;
                unsigned char want = off < 5000
                    ? (unsigned char)pat(off) : 0;
                REQUIRE(raw[TINYCOVE_BATCH_DATA_OFF + off]
                        == want, 145);
            }

        for (i = 0; i < sizeof req; i++)
            ((char *)&req)[i] = 0;
        req.op = TINYCSVC_OP_COVE_CLOSE;
        req.handle = handle;
        rc = tinycvirt_svc_call_raw(&req, &cmp);
        REQUIRE(rc == 0, 146);

        for (i = 0; i < sizeof req; i++)
            ((char *)&req)[i] = 0;
        req.op = TINYCSVC_OP_COVE_FETCH;
        req.handle = handle;
        req.aux = 1;
        rc = tinycvirt_svc_call_raw(&req, &cmp);
        REQUIRE(rc == -9 /* EBADF */, 147);

        tinycplat_puts("PEER-COVE-OK\n");
    }

    /* phase 5a: the daemon dies with a request in flight */
    {
        FILE *f = fopen("/HELLO.TXT", "r");
        REQUIRE(f != NULL && fgetc(f) == 'H', 90);

        errno = 0;
        REQUIRE(fopen("//svc/kill", "r") == NULL
                && errno == ECONNRESET, 91);
        tinycplat_puts("PEER-KILL-ECONNRESET\n");
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_RESTARTING, 92);
        errno = 0;
        REQUIRE(fopen("/HELLO.TXT", "r") == NULL
                && errno == ENOTCONN, 93);
        tinycplat_puts("PEER-RESTARTING-ENOTCONN\n");
        errno = 0;
        REQUIRE(fgetc(f) == EOF && errno == ECONNRESET, 94);
        fclose(f);
        tinycplat_puts("PEER-LIVEHANDLE-ECONNRESET\n");
        for (i = 0; i < 200000; i++)
            if (tinycvirt_svc_state()
                    == TINYCPLAT_STDIO_SVC_READY)
                break;
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_READY, 95);
        f = fopen("/HELLO.TXT", "r");
        REQUIRE(f != NULL && fgetc(f) == 'H', 96);
        fclose(f);
        tinycplat_puts("PEER-BACK-OK\n");
    }

    /* phase 5b: the service kernel restarts itself, at a
     * request; this side only watches the state sequence */
    {
        long iter;
        int saw_reset = 0;

        rc = tinycsvc_peer_request_reboot();
        REQUIRE(rc == 0, 100);
        for (iter = 0; iter < 20000 && !saw_reset; iter++) {
            FILE *f;
            errno = 0;
            f = fopen("/HELLO.TXT", "r");
            if (!f && errno == ECONNRESET)
                saw_reset = 1;
            else if (f)
                fclose(f);
            /* the drop can also be consumed by an
             * incidental call of the iteration itself -
             * the close of the previous file, or the seek
             * its flush performs: whichever call's wait
             * notices the announced restart first takes
             * the framework into RESTARTING, and from
             * there every fopen is gated ENOTCONN, so the
             * ECONNRESET this loop waits for may never be
             * addressed to an fopen at all (measured: the
             * announcement observed by the framework, the
             * loop still timing out).  The state sequence
             * is what this side watches, so watch it
             * directly as well. */
            if (tinycvirt_svc_state()
                    == TINYCPLAT_STDIO_SVC_RESTARTING)
                saw_reset = 1;
        }
        REQUIRE(saw_reset, 101);
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_RESTARTING, 102);
        tinycplat_puts("PEER-KEXEC-RESTARTING\n");
        errno = 0;
        REQUIRE(fopen("/HELLO.TXT", "r") == NULL
                && errno == ENOTCONN, 103);
        tinycplat_puts("PEER-KEXEC-ENOTCONN\n");
        for (iter = 0; iter < 60000; iter++)
            if (tinycvirt_svc_state()
                    == TINYCPLAT_STDIO_SVC_READY)
                break;
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_READY, 104);
        {
            FILE *f = fopen("/HELLO.TXT", "r");
            REQUIRE(f != NULL && fgetc(f) == 'H', 105);
            fclose(f);
        }
        tinycplat_puts("PEER-KEXEC-BACK-OK\n");
    }

    /* phase 6: counters, and the shape of this seat */
    tinycvirt_svc_stats(&stats);
    printf("PEER-STATS bells_in=%llu requests=%llu "
           "restarts=%llu bells_out=%llu\n",
           (unsigned long long)stats.exits,
           (unsigned long long)stats.requests,
           (unsigned long long)stats.restarts,
           (unsigned long long)stats.doorbells);
    REQUIRE(stats.requests > 0 && stats.doorbells > 0, 110);
    REQUIRE(stats.restarts >= 2, 111);
    /* no hypervisor seat exists for this program: the
     * virtualization surface says so itself.  The service
     * was never this program's guest. */
    REQUIRE(!tinycvirt_supported(), 112);
    tinycplat_puts("PEER-NOVM-OK\n");

    tinycplat_puts("PEER-ALL-OK\n");
    return 0;
}
