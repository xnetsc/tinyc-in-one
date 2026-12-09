/* uefi_overwrite.c - a user-style deployment program:
 * deploy the unit into partition 1 of a disk, UEFI,
 * overwrite policy.
 *
 * This is what deploying looks like from the caller's
 * side of the deployment interface (tools/tinycdeploy.h):
 * the program implements the IO callbacks with its
 * platform's disk IO (glue_posix.c), registers the unit's
 * files as sources, and makes one library call.  The
 * library computes the layout and drives every write
 * through the callbacks; this program never touches an
 * offset.
 *
 *   uefi_overwrite <disk> <stub> <payload> <svcimg>
 */
#include <stdio.h>
#include "tinycdeploy.h"
#include "glue.h"

int main(int argc, char **argv)
{
    struct deploy_glue *g = 0;
    struct tinyc_deploy_io io;
    struct tinyc_deploy_partition_options o;
    char err[512];
    int rc;

    if (argc != 5) {
        fprintf(stderr,
                "usage: uefi_overwrite <disk> <stub> "
                "<payload> <svcimg>\n");
        return 2;
    }
    if (glue_open_target(&g, argv[1], -1) != 0) {
        fprintf(stderr, "cannot open disk %s\n", argv[1]);
        return 1;
    }
    glue_add_source(g, argv[2]); /* stub */
    glue_add_source(g, argv[3]); /* payload */
    glue_add_source(g, argv[4]); /* svcimg */
    glue_add_source(g, 0);       /* peerplan: absent */
    glue_fill_io(g, &io);

    tinyc_deploy_partition_options_defaults(&o);
    o.firmware = TINYC_DEPLOY_UEFI;
    o.policy = TINYC_DEPLOY_OVERWRITE;
    o.partition = 1;
    rc = tinyc_deploy_partition(&io, &o, err, sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fprintf(stderr, "deploy failed (%d): %s\n", rc, err);
        glue_close(g);
        return 1;
    }
    printf("DEPLOY-OK uefi overwrite\n");
    glue_close(g);
    return 0;
}
