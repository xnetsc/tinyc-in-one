/* cloud.c - probe payload for the cloud-image acceptance
 * (tests/cloudimg): the flat program of the deployment
 * unit, in the peer seat, on a machine whose only disk
 * is the deployment image itself.
 *
 * What it proves, in order:
 *   1. the service channel comes up beside it and the
 *      daemon's capabilities name the FAT filesystem and
 *      the network - the FAT volume here is the image's
 *      own data partition, reached by the service kernel
 *      over virtio-blk (there is no other disk);
 *   2. a file seeded into that partition at image-build
 *      time reads back through the stdio spellings;
 *   3. a TCP round trip to the harness's host peer goes
 *      out through the service kernel's virtio-net
 *      device and comes back (the harness captures the
 *      frames on the link as its own evidence);
 *   4. the virtualization surface's own report for this
 *      seat: it says this program has no hypervisor seat
 *      here - the named refusal the audit leg asks for,
 *      in the surface's own encoding.  (The confidential-
 *      computing probe surface is not part of this tree's
 *      library at all; that is an integration joint,
 *      named in the round's CHECK, not something this
 *      payload can reach around.)
 */
#include <stdio.h>
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycvirt-svc.h"
#include "tinycsvc-peer.h"

/* the freestanding header set has no <string.h>; the
 * platform library provides the mem* family (the same
 * extern shape the tinycplat payloads use) */
extern void *memset(void *s, int c, unsigned long n);
extern int memcmp(const void *a, const void *b,
                  unsigned long n);

#define HOST_IP_BE 0x0202000Au /* 10.0.2.2, network order */

static int fail(int code)
{
    printf("CLOUD-FAIL %d\n", code);
    return code;
}

int main(void)
{
    struct tinycvirt_svc_options opts;
    int rc, i;

    tinycplat_console_bringup(NULL);
    tinycplat_puts("CLOUD-BOOT\n");

    memset(&opts, 0, sizeof opts);
    opts.enable = 1;
    opts.dns_ip = HOST_IP_BE;
    opts.dns_port = 41053;
    rc = tinycvirt_svc_enable(&opts);
    if (rc != 0)
        return fail(20);
    if (tinycvirt_svc_state() != TINYCPLAT_STDIO_SVC_READY)
        return fail(21);
    printf("CLOUD-READY caps=%x\n",
           tinycvirt_svc_capabilities());
    if ((tinycvirt_svc_capabilities() &
         (TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_NET)) !=
        (TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_NET))
        return fail(22);
    tinycvirt_svc_bind_stdio();

    /* the seeded file, off the image's own data
     * partition through the file service */
    {
        FILE *f = fopen("/HELLO.TXT", "r");
        char buf[64];
        size_t n;
        if (!f)
            return fail(30);
        n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[n] = 0;
        if (n == 0 || buf[0] != 'H')
            return fail(31);
        printf("CLOUD-FILE %s", buf);
        if (buf[n - 1] != '\n')
            printf("\n");
        tinycplat_puts("CLOUD-FILE-OK\n");
    }

    /* TCP echo against the host peer, through the
     * service kernel's virtio-net device */
    {
        struct tinycvirt_svc_sock s;
        static unsigned char buf[256], back[256];
        size_t got = 0;
        for (i = 0; i < 256; i++)
            buf[i] = (unsigned char)(i * 7 + 1);
        if (tinycvirt_svc_sock_open(0, &s) != 0)
            return fail(40);
        if (tinycvirt_svc_sock_connect(&s, HOST_IP_BE,
                                       41001) != 0)
            return fail(41);
        if (tinycvirt_svc_sock_send(&s, buf, 256) != 256)
            return fail(42);
        while (got < 256) {
            long n = tinycvirt_svc_sock_recv(
                &s, back + got, 256 - got);
            if (n <= 0)
                return fail(43);
            got += (size_t)n;
        }
        if (memcmp(buf, back, 256) != 0)
            return fail(44);
        tinycvirt_svc_sock_close(&s);
        tinycplat_puts("CLOUD-NET-OK\n");
    }

    /* the virtualization surface's report for this
     * seat, in its own encoding */
    printf("CLOUD-NOVM supported=%d\n",
           tinycvirt_supported() ? 1 : 0);
    if (tinycvirt_supported())
        return fail(50);

    tinycplat_puts("CLOUD-ALL-OK\n");
    return 0;
}
