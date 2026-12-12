/* payload.c - a bare-metal x86_64-none program.
 *
 * No operating system underneath: the platform library
 * bundled with the compiler (libtinycplat.a) provides the
 * console and the machine-level surfaces. This payload
 * prints over the serial console and probes the CPU's
 * virtualization facility through the data-level virt API
 * (no VMX instruction is executed, so the probe answer is
 * a plain value the program can report).
 *
 * Referencing the virt surface marks the program as a
 * deployment unit: the compiler places the target's peer
 * service image (service-x86_64-peer-none.img) and its
 * partition plan (peerplan-x86_64.bin) next to the output
 * binary at link time; the entry stub starts the service
 * from the plan when the unit boots.
 */
#include "tinycplat.h"
#include "tinycvirt.h"

static void print_int(int v)
{
    char buf[16];
    int i = 0;
    unsigned u;
    if (v < 0) { tinycplat_puts("-"); u = (unsigned)-v; }
    else u = (unsigned)v;
    if (!u) { tinycplat_puts("0"); return; }
    while (u) { buf[i++] = (char)('0' + (u % 10)); u /= 10; }
    while (i) {
        char s[2];
        s[0] = buf[--i];
        s[1] = '\0';
        tinycplat_puts(s);
    }
}

int main(void)
{
    struct tinycvirt_x86_vmx_caps caps;
    int rc;

    tinycplat_console_bringup(0);
    tinycplat_puts("flat: bare-metal x86_64-none payload (no OS underneath)\n");

    rc = tinycvirt_x86_vmx_probe(&caps);
    tinycplat_puts("flat: tinycvirt_x86_vmx_probe rc=");
    print_int(rc);
    if (rc == TINYCVIRT_E_NODEV)
        tinycplat_puts(" (TINYCVIRT_E_NODEV: no VMX facility on this CPU)");
    tinycplat_puts(", caps.supported=");
    print_int(caps.supported);
    tinycplat_puts("\nflat: done\n");
    return 0;
}
