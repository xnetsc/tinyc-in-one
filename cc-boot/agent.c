/* agent.c - the acceptance-test agent of the unified
 * confidential-computing flow: one agent source for every
 * VM-shaped technology, standing in for a user's agent so
 * the acceptance runs can see the checker's handover and
 * the measurement-context seam working end to end.
 *
 * It announces itself with the flow's agent marker, reads
 * the handover environment the checker passed (the same
 * names on every technology), fetches its measurement
 * context through the seam client - under an environment
 * with no guest channel (a plain emulator run) the client
 * must refuse by name, and that named refusal is part of
 * what the run checks - starts the verified business
 * container images the checker handed over (CC_CONTAINER)
 * through the boot image's container runtime, and finally
 * powers the machine off so the harness sees a clean
 * exit. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reboot.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ccflow-client.h"

/* Start one verified container image through the boot
 * image's container runtime and wait for it: the runtime
 * is /ccrun, a verified file of the root like this agent,
 * and the image path is the checker's measured handover
 * value - this agent starts nothing the checker did not
 * verify. */
static void run_container(const char *image)
{
    pid_t pid;
    int status;

    printf("CCAGT: container launch %s via /ccrun\n", image);
    fflush(stdout);
    pid = fork();
    if (pid == 0) {
        execl("/ccrun", "/ccrun", image, (char *)NULL);
        printf("CCAGT: container exec /ccrun failed\n");
        fflush(stdout);
        _exit(127);
    }
    if (pid < 0 || waitpid(pid, &status, 0) < 0) {
        printf("CCAGT: container %s launch failed\n", image);
        fflush(stdout);
        return;
    }
    if (WIFEXITED(status))
        printf("CCAGT: container %s exit=%d\n", image,
               WEXITSTATUS(status));
    else
        printf("CCAGT: container %s killed sig=%d\n", image,
               WTERMSIG(status));
    fflush(stdout);
}

int main(int argc, char **argv)
{
    uint8_t ctx[64];
    uint32_t len = 0, i;
    int rc;

    (void)argc;
    printf("CCAGT: started entry=%s\n", argv[0]);
    printf("CCAGT: root=%s data=%s\n",
           getenv("CC_ROOT_DEV") ? getenv("CC_ROOT_DEV") : "-",
           getenv("CC_DATA_DEV") ? getenv("CC_DATA_DEV") : "-");
    fflush(stdout);

    rc = tinyc_ccflow_measurement(ctx, &len);
    if (rc == TINYC_CCFLOW_OK) {
        printf("CCAGT: measurement len=%u ", len);
        for (i = 0; i < len; i++)
            printf("%02x", ctx[i]);
        printf("\n");
    } else if (rc == TINYC_CCFLOW_E_NODEV) {
        printf("CCAGT: measurement unavailable: no guest channel\n");
    } else {
        printf("CCAGT: measurement refused rc=%d\n", rc);
    }
    fflush(stdout);

    {
        const char *cc = getenv("CC_CONTAINER");
        if (cc && *cc) {
            char list[8192];
            char *save = NULL, *tok;
            snprintf(list, sizeof list, "%s", cc);
            for (tok = strtok_r(list, ":", &save); tok;
                 tok = strtok_r(NULL, ":", &save))
                run_container(tok);
        }
    }

    sync();
    reboot(RB_POWER_OFF);
    return 0;
}
