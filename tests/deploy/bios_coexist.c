/* bios_coexist.c - a user-style deployment program:
 * deploy the unit into partition 1 of a disk, BIOS,
 * coexist policy (the active flags, and with them the
 * disk's boot target, are left alone).  See
 * uefi_overwrite.c for the shape.
 *
 *   bios_coexist <disk> <stub> <payload> <svcimg>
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
                "usage: bios_coexist <disk> <stub> "
                "<payload> <svcimg>\n");
        return 2;
    }
    if (glue_open_target(&g, argv[1], -1) != 0) {
        fprintf(stderr, "cannot open disk %s\n", argv[1]);
        return 1;
    }
    glue_add_source(g, argv[2]);
    glue_add_source(g, argv[3]);
    glue_add_source(g, argv[4]);
    glue_add_source(g, 0);
    glue_fill_io(g, &io);

    tinyc_deploy_partition_options_defaults(&o);
    o.firmware = TINYC_DEPLOY_BIOS;
    o.policy = TINYC_DEPLOY_COEXIST;
    o.partition = 1;
    rc = tinyc_deploy_partition(&io, &o, err, sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fprintf(stderr, "deploy failed (%d): %s\n", rc, err);
        glue_close(g);
        return 1;
    }
    printf("DEPLOY-OK bios coexist\n");
    glue_close(g);
    return 0;
}
