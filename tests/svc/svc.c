/* svc.c - acceptance payload for the framework's service
 * component (tinycvirt-svc.h): the service Linux running
 * beside this program on its own CPUs and memory, started
 * by the entry stub from the deployment's partition plan,
 * serving files and sockets over the service channel.
 *
 * What this program does with the service, in order:
 *
 *   1. the switch and the state query: enable (the image
 *      comes from the boot handoff - the selection point left
 *      at its default), READY, the reported capabilities;
 *   2. the lifecycle gate per state: CLOSED after disable
 *      fails a new file call with ENOTCONN at once; enable
 *      brings the service back, and keeps bringing it back
 *      across a run of disable / enable cycles;
 *   3. the file legs the stdio payload does not cover: a
 *      write/read round trip on the ext4 partition and on
 *      the NTFS disk, through the stdio spellings;
 *   4. the socket legs: DNS resolution, a TCP echo round
 *      trip and a UDP echo round trip against the harness's
 *      host peer, through the service's assigned NIC;
 *   5. the restart leg: the daemon is killed through its
 *      test trigger with a request in flight - that request
 *      fails with ECONNRESET, a new call in RESTARTING fails
 *      with ENOTCONN, a live handle's next read fails with
 *      ECONNRESET, and after the service is back the surface
 *      serves again;
 *   6. the framework counters (interrupts taken from the
 *      service, requests, restarts, doorbells).
 *
 * Nothing else about the service appears here: no partition
 * setup, no device assignment, no channel handling - the
 * partition is the stub's and the plan's, the channel is
 * the framework's, and this program is the evidence.
 */
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycvirt-svc.h"

static int fail(int code)
{
    tinycplat_puts("SVC-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

#define REQUIRE(cond, code) \
    do { if (!(cond)) return fail(code); } while (0)

static unsigned pat(unsigned i) { return (i * 7 + 3) & 0xFF; }
static unsigned pat2(unsigned i) { return (i * 3 + 1) & 0xFF; }

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */

/* 10.0.2.2 in network byte order, as an in_addr value */
#define HOST_IP_BE 0x0202000Au

static int write_read_back(const char *path, unsigned n,
                           unsigned (*p)(unsigned), int code)
{
    static unsigned char buf[4096], back[4096];
    struct stat st;
    FILE *f;
    unsigned i;

    for (i = 0; i < n; i++)
        buf[i] = (unsigned char)p(i);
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
        REQUIRE(back[i] == (unsigned char)p(i), code + 7);
    return 0;
}

int main(void)
{
    struct tinycvirt_svc_options opts;
    struct tinycvirt_svc_stats stats;
    int rc, i;

    tinycplat_console_bringup(NULL);
    tinycplat_puts("SVC-BOOT\n");

    /* phase 1: enable.  The image selection stays at its
     * default (the boot handoff's image); only the resolver
     * endpoint is named, because the harness peer is not the
     * default resolver. */
    for (i = 0; i < (int)sizeof opts; i++)
        ((char *)&opts)[i] = 0;
    opts.enable = 1;
    opts.dns_ip = HOST_IP_BE;
    opts.dns_port = 41053;
    rc = tinycvirt_svc_enable(&opts);
    REQUIRE(rc == 0, 20);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
            21);
    printf("SVC-READY caps=%x\n", tinycvirt_svc_capabilities());
    REQUIRE(tinycvirt_svc_capabilities()
            == (TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_FS_EXT4
                | TINYCSVC_CAP_FS_NTFS | TINYCSVC_CAP_NET), 22);
    tinycvirt_svc_bind_stdio();

    /* phase 2: CLOSED gate, then back */
    REQUIRE(tinycvirt_svc_disable() == 0, 23);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_CLOSED,
            24);
    errno = 0;
    REQUIRE(fopen("/HELLO.TXT", "r") == NULL && errno == ENOTCONN,
            25);
    tinycplat_puts("SVC-CLOSED-ENOTCONN\n");
    REQUIRE(tinycvirt_svc_enable(&opts) == 0, 26);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
            27);
    tinycplat_puts("SVC-REENABLED\n");

    /* phase 2b: the cycle, three more times - every
     * re-enable adopts the same daemon life's session
     * again (the daemon was never stopped; its boot
     * HELLO was consumed by the first enable, so each
     * re-enable goes through the re-hello ask), and the
     * surface serves after each */
    for (i = 0; i < 3; i++) {
        FILE *f;
        REQUIRE(tinycvirt_svc_disable() == 0, 28);
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_CLOSED, 28);
        REQUIRE(tinycvirt_svc_enable(&opts) == 0, 29);
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_READY, 29);
        f = fopen("/HELLO.TXT", "r");
        REQUIRE(f != NULL && fgetc(f) == 'H', 29);
        fclose(f);
    }
    tinycplat_puts("SVC-CYCLES-OK\n");

    /* phase 3: the ext4 and NTFS legs */
    rc = write_read_back("//ext4/E.TXT", 3000, pat, 30);
    if (rc)
        return rc;
    tinycplat_puts("SVC-EXT4-OK\n");
    rc = write_read_back("//ntfs/N.TXT", 1500, pat2, 40);
    if (rc)
        return rc;
    tinycplat_puts("SVC-NTFS-OK\n");

    /* phase 4: sockets */
    {
        uint32_t ip = 0;
        struct tinycvirt_svc_sock s;
        static unsigned char buf[1024], back[1024];

        rc = tinycvirt_svc_dns_resolve("svc.test", &ip);
        REQUIRE(rc == 0 && ip == HOST_IP_BE, 50);
        tinycplat_puts("SVC-DNS-OK\n");

        for (i = 0; i < 1024; i++)
            buf[i] = (unsigned char)pat((unsigned)i);
        REQUIRE(tinycvirt_svc_sock_open(0, &s) == 0, 51);
        REQUIRE(tinycvirt_svc_sock_connect(&s, ip, 41001) == 0,
                52);
        REQUIRE(tinycvirt_svc_sock_send(&s, buf, 1024) == 1024,
                53);
        {
            long got = 0;
            while (got < 1024) {
                long n = tinycvirt_svc_sock_recv(
                    &s, back + got, 1024 - (unsigned long)got);
                REQUIRE(n > 0, 54);
                got += n;
            }
        }
        for (i = 0; i < 1024; i++)
            REQUIRE(back[i] == buf[i], 55);
        REQUIRE(tinycvirt_svc_sock_close(&s) == 0, 56);
        tinycplat_puts("SVC-TCP-OK\n");

        for (i = 0; i < 256; i++)
            buf[i] = (unsigned char)pat2((unsigned)i);
        REQUIRE(tinycvirt_svc_sock_open(1, &s) == 0, 57);
        REQUIRE(tinycvirt_svc_sock_connect(&s, ip, 41002) == 0,
                58);
        REQUIRE(tinycvirt_svc_sock_send(&s, buf, 256) == 256,
                59);
        REQUIRE(tinycvirt_svc_sock_recv(&s, back, 256) == 256,
                60);
        for (i = 0; i < 256; i++)
            REQUIRE(back[i] == buf[i], 61);
        REQUIRE(tinycvirt_svc_sock_close(&s) == 0, 62);
        tinycplat_puts("SVC-UDP-OK\n");
    }

    /* phase 5: the daemon dies with a request in flight */
    {
        FILE *f = fopen("/HELLO.TXT", "r");
        REQUIRE(f != NULL && fgetc(f) == 'H', 70);

        errno = 0;
        REQUIRE(fopen("//svc/kill", "r") == NULL
                && errno == ECONNRESET, 71);
        tinycplat_puts("SVC-KILL-ECONNRESET\n");

        /* RESTARTING: a new operation fails at once */
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_RESTARTING, 72);
        errno = 0;
        REQUIRE(fopen("/HELLO.TXT", "r") == NULL
                && errno == ENOTCONN, 73);
        tinycplat_puts("SVC-RESTARTING-ENOTCONN\n");

        /* the live handle's next read: the named disconnect */
        errno = 0;
        REQUIRE(fgetc(f) == EOF && errno == ECONNRESET, 74);
        fclose(f);
        tinycplat_puts("SVC-LIVEHANDLE-ECONNRESET\n");

        /* poll the state query until the framework is back */
        for (i = 0; i < 200000; i++)
            if (tinycvirt_svc_state()
                    == TINYCPLAT_STDIO_SVC_READY)
                break;
        REQUIRE(tinycvirt_svc_state()
                == TINYCPLAT_STDIO_SVC_READY, 75);
        f = fopen("/HELLO.TXT", "r");
        REQUIRE(f != NULL && fgetc(f) == 'H', 76);
        fclose(f);
        tinycplat_puts("SVC-BACK-OK\n");
    }

    /* phase 6: counters */
    tinycvirt_svc_stats(&stats);
    printf("SVC-STATS exits=%llu requests=%llu restarts=%llu "
           "doorbells=%llu\n",
           (unsigned long long)stats.exits,
           (unsigned long long)stats.requests,
           (unsigned long long)stats.restarts,
           (unsigned long long)stats.doorbells);
    REQUIRE(stats.restarts >= 1, 80);
    REQUIRE(stats.exits > 0 && stats.requests > 0, 81);

    tinycplat_puts("SVC-ALL-OK\n");
    return 0;
}
