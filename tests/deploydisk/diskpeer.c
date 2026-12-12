/* diskpeer.c - payload for the deploy-disk peer proof
 * (tests/deploydisk): a flat program that reaches its
 * files through the peer seat's service channel, on a
 * machine the entry stub partitioned from a deploy image.
 *
 * The shape under proof is the one the demo's service
 * variant needs and no suite had covered whole: the disk
 * is a deployment image built through the deployment
 * interface from the packaged assets (the packaged UEFI
 * stub, this payload, the packaged peer service image and
 * its packaged partition plan).  The stub reads the plan
 * from the ESP, partitions the machine and starts the
 * service Linux beside this program; the service's FAT
 * filesystem is the image's own data partition (the third
 * candidate in its device table, /dev/vda2 - the harness
 * fixture disks of tests/peer are not attached here).
 *
 * In order, this program:
 *
 *   1. reads the peer descriptor out of the boot handoff;
 *   2. enables the service and requires the FAT capability
 *      (the only filesystem this machine can carry);
 *   3. reads the data partition's seed file through the
 *      stdio spellings and checks its bytes;
 *   4. writes a patterned file to the same partition,
 *      reads it back and checks every byte.
 *
 * The host driver additionally checks, on the image after
 * the run, that the written file's bytes are on the disk.
 * The network, CPU-migration, memory-lending and lifecycle
 * legs of the seat are tests/peer's; this payload is the
 * file leg alone, on the deploy-disk shape.
 */
#include <stdio.h>
#include <sys/stat.h>
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycvirt-svc.h"
#include "tinycsvc-peer.h"

static int fail(int code)
{
    tinycplat_puts("DISKPEER-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

#define REQUIRE(cond, code) \
    do { if (!(cond)) return fail(code); } while (0)

static unsigned pat(unsigned i) { return (i * 7 + 3) & 0xFF; }

/* the harness host's address on the user network, the
 * same configuration tests/peer's payload hands the
 * service; no leg of this program resolves or connects -
 * the values are inert configuration here, the channel
 * and the FAT mount are all this run exercises */
#define HOST_IP_BE 0x0202000Au

static const char HELLO[] =
    "Hello, flat world!\nSecond line 12345\n";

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

int main(void)
{
    const struct tinycplat_peer_desc *desc;
    struct tinycvirt_svc_options opts;
    unsigned caps;
    int rc, i;

    tinycplat_console_bringup(NULL);
    tinycplat_puts("DISKPEER-BOOT\n");

    /* the partition we booted into */
    desc = tinycsvc_peer_desc();
    REQUIRE(desc != 0, 10);
    REQUIRE(tinycsvc_peer_ledger() != 0, 11);
    printf("DISKPEER-DESC win=%llx pool=%llx/%llx svc_cpus=%x "
           "flat_cpus=%x mig=%u\n",
           (unsigned long long)desc->window_pa,
           (unsigned long long)desc->pool_pa,
           (unsigned long long)desc->pool_size,
           desc->svc_cpu_mask, desc->flat_cpu_mask,
           desc->migratable_idx);
    tinycplat_puts("DISKPEER-DESC-OK\n");

    /* the channel: enable, then the file legs */
    for (i = 0; i < (int)sizeof opts; i++)
        ((char *)&opts)[i] = 0;
    opts.enable = 1;
    opts.dns_ip = HOST_IP_BE;
    opts.dns_port = 41053;
    rc = tinycvirt_svc_enable(&opts);
    REQUIRE(rc == 0, 20);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
            21);
    caps = tinycvirt_svc_capabilities();
    printf("DISKPEER-READY caps=%x\n", caps);
    REQUIRE(caps & TINYCSVC_CAP_FS_FAT, 22);
    tinycvirt_svc_bind_stdio();

    /* the seed the image was built with, read through the
     * service from the image's own data partition */
    {
        static unsigned char buf[128];
        FILE *f = fopen("/HELLO.TXT", "r");
        size_t n, i;

        REQUIRE(f != NULL, 30);
        n = fread(buf, 1, sizeof buf, f);
        REQUIRE(fclose(f) == 0, 31);
        REQUIRE(n == sizeof HELLO - 1, 32);
        for (i = 0; i < n; i++)
            REQUIRE(buf[i] == (unsigned char)HELLO[i], 33);
    }
    tinycplat_puts("DISKPEER-SEED-OK\n");

    rc = write_read_back("/DISKPEER.TXT", 3000, 40);
    if (rc)
        return rc;
    tinycplat_puts("DISKPEER-FILE-OK\n");

    tinycplat_puts("DISKPEER-ALL-OK\n");
    return 0;
}
