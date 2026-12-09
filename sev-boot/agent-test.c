/* agent-test.c - the acceptance-test agent for the measured
 * boot chain (round 159).  This is test equipment, not a
 * shipped component: it stands in for a user's agent so the
 * qemu acceptance run can see the handover happen.
 *
 * It announces itself with a named marker, then walks the
 * derived-key client exactly as a real agent would.  Under
 * the acceptance environment (plain qemu, no SNP) the device
 * is absent and the client must say so by name - that named
 * refusal is part of what the run checks.  Finally it powers
 * the machine off so the harness sees a clean exit. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/reboot.h>
#include <unistd.h>

#include "sev-guest-client.h"

int main(int argc, char **argv)
{
    struct tinyc_sev_key_request req;
    uint8_t key[32];
    uint32_t fw = 0;
    int rc;

    (void)argc;
    printf("SEVAGENT: started entry=%s\n", argv[0]);
    printf("SEVAGENT: root=%s data=%s\n",
           getenv("SEV_ROOT_DEV") ? getenv("SEV_ROOT_DEV") : "-",
           getenv("SEV_DATA_DEV") ? getenv("SEV_DATA_DEV") : "-");
    fflush(stdout);

    req.root_key_select = TINYC_SEV_ROOT_VCEK;
    req.guest_field_select = TINYC_SEV_FIELD_MEASUREMENT;
    req.guest_svn = 0;
    req.tcb_version = 0;
    req.vmpl = 0;
    rc = tinyc_sev_derive_key(&req, key, &fw);
    if (rc == TINYC_SEV_OK) {
        printf("SEVAGENT: derive ok\n");
    } else if (rc == TINYC_SEV_E_NODEV) {
        printf("SEVAGENT: derive unavailable: no SNP guest device\n");
    } else {
        printf("SEVAGENT: derive refused rc=%d fw=%u\n", rc, fw);
    }
    fflush(stdout);

    sync();
    reboot(RB_POWER_OFF);
    return 0;
}
