/* virtsvc.c - payload for the round-236 end-to-end proof
 * (tests/deploydisk, second case): a flat program whose
 * only framework references are the virtualization surface
 * and, through it, the deployment unit it forms.
 *
 * The shape under proof is the round's rule: a program
 * that references the virtualization surface forms a
 * deployment unit of three files - the program, the peer
 * service image and its partition plan - because running
 * a virtual machine takes the flat side's execution and
 * the service Linux's basic capabilities (the guest's
 * image and devices come through the service), and the
 * service is started by the entry stub from the plan when
 * the unit boots.  This payload is compiled by the shipped
 * dist compiler, so the pair beside its output is the
 * compiler's own placement, and the disk is built from
 * exactly those placed files.
 *
 * In order, this program:
 *
 *   1. probes the CPU's virtualization facility through
 *      the data-level virt API (the surface reference that
 *      forms the unit; no VMX instruction is executed, so
 *      the probe answer is a plain value to report);
 *   2. reads the peer descriptor out of the boot handoff -
 *      the descriptor exists only because the stub
 *      partitioned the machine from the placed plan and
 *      started the service beside this program;
 *   3. enables the service and requires the FAT
 *      capability: the channel to the already-running
 *      service is the proof the service is up;
 *   4. reads the data partition's seed file through the
 *      stdio spellings and checks its bytes;
 *   5. writes a patterned file to the same partition,
 *      reads it back and checks every byte.
 *
 * The host driver additionally checks, on the image after
 * the run, that the written file's bytes are on the disk.
 */
#include <stdio.h>
#include <sys/stat.h>
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycvirt-svc.h"
#include "tinycsvc-peer.h"

static int fail(int code)
{
    tinycplat_puts("VIRTSVC-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

#define REQUIRE(cond, code) \
    do { if (!(cond)) return fail(code); } while (0)

static unsigned pat(unsigned i) { return (i * 7 + 3) & 0xFF; }

/* the harness host's address on the user network; no leg
 * of this program resolves or connects - the values are
 * inert configuration here */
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
    struct tinycvirt_x86_vmx_caps caps;
    struct tinycvirt_svc_options opts;
    unsigned svc_caps;
    int rc, i;

    tinycplat_console_bringup(NULL);
    tinycplat_puts("VIRTSVC-BOOT\n");

    /* 1. the virtualization surface: a data-level probe,
     * the reference that forms the deployment unit */
    rc = tinycvirt_x86_vmx_probe(&caps);
    printf("VIRTSVC-VMX rc=%d supported=%d\n", rc,
           caps.supported);
    tinycplat_puts("VIRTSVC-VMX-OK\n");

    /* 2. the partition we booted into: present only
     * because the stub started the service beside us */
    desc = tinycsvc_peer_desc();
    REQUIRE(desc != 0, 10);
    REQUIRE(tinycsvc_peer_ledger() != 0, 11);
    tinycplat_puts("VIRTSVC-DESC-OK\n");

    /* 3. the channel to the already-running service */
    for (i = 0; i < (int)sizeof opts; i++)
        ((char *)&opts)[i] = 0;
    opts.enable = 1;
    opts.dns_ip = HOST_IP_BE;
    opts.dns_port = 41053;
    rc = tinycvirt_svc_enable(&opts);
    REQUIRE(rc == 0, 20);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
            21);
    svc_caps = tinycvirt_svc_capabilities();
    printf("VIRTSVC-READY caps=%x\n", svc_caps);
    REQUIRE(svc_caps & TINYCSVC_CAP_FS_FAT, 22);
    tinycvirt_svc_bind_stdio();

    /* 4. the seed, read through the service */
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
    tinycplat_puts("VIRTSVC-SEED-OK\n");

    /* 5. the write leg, through the same channel */
    rc = write_read_back("/VIRTSVC.TXT", 3000, 40);
    if (rc)
        return rc;
    tinycplat_puts("VIRTSVC-FILE-OK\n");

    tinycplat_puts("VIRTSVC-ALL-OK\n");
    return 0;
}
