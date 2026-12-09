/* svc.c - acceptance payload for the framework's service
 * component (tinycvirt-svc.h): the service Linux running in
 * its own VM beside this program, serving files and sockets
 * over the service channel.
 *
 * What this program does with the service, in order:
 *
 *   0. a positive control: a user VM of this program's own,
 *      run through the public virtualization surface with a
 *      counting interception handler and a counting backend
 *      registered.  The counters prove themselves live here;
 *      every later phase asserts they never move again -
 *      the service VM's exits are the framework's own, and
 *      none of them reaches a user callback.
 *   1. the switch and the state query: enable (the image
 *      comes from the boot handoff - the selection point left
 *      at its default), READY, the reported capabilities;
 *   2. the lifecycle gate per state: CLOSED after disable
 *      fails a new file call with ENOTCONN at once; enable
 *      brings the service back;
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
 *      ECONNRESET, and after the framework brings the
 *      service back the surface serves again;
 *   6. the framework counters (exits serviced, requests,
 *      restarts, doorbells).
 *
 * Nothing else about the service appears here: no VM setup,
 * no device assignment, no channel handling - those are the
 * framework's, and this program is the evidence.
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
/* phase 0: the positive control (a user VM of our own)                */
/* ------------------------------------------------------------------ */

#define CTL_RAM   0x44000000ul
#define CTL_STACK 0x45000000ul
static volatile uint64_t *const CTL_BOX =
    (volatile uint64_t *)CTL_RAM;

static struct tinycvirt_vm ctl_vm;
static struct tinycvirt_vcpu ctl_vcpu;
static uint8_t ctl_pool[1024 * 1024] __attribute__((aligned(8192)));

static unsigned long user_handler_calls;
static unsigned long user_backend_calls;

static void ctl_guest(void)
{
    struct tinycvirt_a64_smc_args a;
    int i;
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 1;
    a.x[1] = 0x1111;
    tinycvirt_a64_hvc_call(&a);
    if (a.x[1] != 0x2222ul) {
        CTL_BOX[0] = 61;
        for (;;)
            ;
    }
    CTL_BOX[0] = 0x600D;
    for (i = 0; i < 8; i++)
        a.x[i] = 0;
    a.x[0] = 9;                 /* the handler terminates us */
    tinycvirt_a64_hvc_call(&a);
    CTL_BOX[0] = 62;            /* must not be reached */
    for (;;)
        ;
}

static enum tinycvirt_exit_decision ctl_backend(
    struct tinycvirt_vcpu *v, void *ctx)
{
    (void)v; (void)ctx;
    user_backend_calls++;
    return TINYCVIRT_EXIT_TERMINATE;
}

static enum tinycvirt_exit_decision ctl_handler(
    struct tinycvirt_vcpu *v, void *ctx)
{
    (void)ctx;
    user_handler_calls++;
    if (v->exit.reason != TINYCVIRT_EXIT_HYPERCALL)
        return TINYCVIRT_EXIT_TERMINATE;
    if (v->regs.x[0] == 1) {
        v->regs.x[1] = 0x2222;
        return TINYCVIRT_EXIT_RESUME;
    }
    return TINYCVIRT_EXIT_TERMINATE;
}

static int control_phase(void)
{
    struct tinycvirt_run_options opts;
    unsigned long off, exits = 0;
    int rc;

    REQUIRE(tinycvirt_supported(), 10);
    rc = tinycvirt_vm_create(&ctl_vm, ctl_pool,
                                 sizeof ctl_pool, 1);
    REQUIRE(rc == TINYCVIRT_OK, 11);
    for (off = 0; off < 0x1000000ul; off += 4096) {
        rc = tinycvirt_vm_map(&ctl_vm, 0x40100000ul + off,
                                  0x40100000ul + off,
                                  TINYCVIRT_S2_RWX);
        REQUIRE(rc == TINYCVIRT_OK, 12);
    }
    rc = tinycvirt_vcpu_create(&ctl_vm, &ctl_vcpu);
    REQUIRE(rc == TINYCVIRT_OK, 13);
    tinycvirt_exit_backend_register(ctl_backend, 0);

    CTL_BOX[0] = 0;
    opts.vm = &ctl_vm;
    opts.vcpu = &ctl_vcpu;
    opts.s2_pool = 0;
    opts.s2_pool_size = 0;
    opts.vmid = 1;
    opts.guest_base = CTL_RAM;
    opts.ram_size = 0x1000000ul;
    opts.image = 0;
    opts.image_size = 0;
    opts.entry = (uint64_t)(unsigned long)ctl_guest;
    opts.stack_top = CTL_STACK;
    opts.on_exit = ctl_handler;
    opts.ctx = 0;
    rc = tinycvirt_guest_run(&opts, &exits);
    REQUIRE(rc == TINYCVIRT_RUN_TERMINATED, 14);
    REQUIRE(CTL_BOX[0] == 0x600D, 15);
    REQUIRE(user_handler_calls >= 2, 16);   /* the counter lives */
    REQUIRE(user_backend_calls == 0, 17);   /* never forwarded */
    tinycvirt_vm_destroy(&ctl_vm);
    printf("USERVM-OK handler=%lu backend=%lu\n",
           user_handler_calls, user_backend_calls);
    return 0;
}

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
    unsigned long handler_mark, backend_mark;
    int rc, i;

    tinycplat_console_bringup(NULL);
    tinycplat_puts("SVC-BOOT\n");

    rc = control_phase();
    if (rc)
        return rc;
    handler_mark = user_handler_calls;
    backend_mark = user_backend_calls;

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

    /* phase 6: counters, and the control counters unmoved */
    tinycvirt_svc_stats(&stats);
    printf("SVC-STATS exits=%llu requests=%llu restarts=%llu "
           "doorbells=%llu\n",
           (unsigned long long)stats.exits,
           (unsigned long long)stats.requests,
           (unsigned long long)stats.restarts,
           (unsigned long long)stats.doorbells);
    REQUIRE(stats.restarts >= 1, 80);
    REQUIRE(stats.exits > 0 && stats.requests > 0, 81);
    REQUIRE(user_handler_calls == handler_mark
            && user_backend_calls == backend_mark, 82);
    printf("USERVM-UNTOUCHED handler=%lu backend=%lu\n",
           user_handler_calls, user_backend_calls);

    tinycplat_puts("SVC-ALL-OK\n");
    return 0;
}
