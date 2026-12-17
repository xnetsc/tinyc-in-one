/* deployboot.c - the suite's user-style program for
 * the boot entry surface: subcommands drive one
 * library call each over a fixture disk and an OVMF
 * VARS file, so the harness can compose legs out of
 * them and read the results back with the query.
 *
 *   deployboot query          <disk> <vars>
 *   deployboot apply-multi    <disk> <vars> <backupdir>
 *   deployboot apply-single   <disk> <vars> <backupdir>
 *   deployboot restore        <vars> <backupdir> <name>
 *   deployboot deploy         <disk> <vars> <backupdir>
 *                             <stub> <payload>
 *   deployboot query-bios     <disk>
 *
 * The disk identity (the MBR signature) is read from
 * the disk's own sector 0: the caller knows its disk,
 * the library checks the identity against the bytes.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tinycdeploy.h"
#include "glue.h"
#include "glue_vars.h"

static uint32_t disk_signature(const char *path)
{
    FILE *f = fopen(path, "rb");
    unsigned char mbr[512];
    uint32_t sig;
    if (!f)
        return 0;
    if (fread(mbr, 1, 512, f) != 512) {
        fclose(f);
        return 0;
    }
    fclose(f);
    sig = (uint32_t)mbr[440] | ((uint32_t)mbr[441] << 8) |
          ((uint32_t)mbr[442] << 16) |
          ((uint32_t)mbr[443] << 24);
    return sig;
}

static void fill_identity(const char *disk,
                          struct tinyc_deploy_disk_id *d)
{
    memset(d, 0, sizeof *d);
    d->kind = TINYC_DEPLOY_DISK_MBR;
    d->disk_signature = disk_signature(disk);
    d->partition = 1;
}

static int open_io(const char *disk, struct deploy_glue **g,
                   struct tinyc_deploy_io *io)
{
    if (glue_open_target(g, disk, -1) != 0) {
        fprintf(stderr, "cannot open disk %s\n", disk);
        return -1;
    }
    glue_fill_io(*g, io);
    return 0;
}

static int do_query(const char *disk, const char *vars_path,
                    int bios)
{
    struct deploy_glue *g = 0;
    struct tinyc_deploy_io io;
    struct vars_ovmf_ctx vc;
    struct tinyc_deploy_vars vars;
    struct tinyc_deploy_boot_query_options o;
    struct tinyc_deploy_boot_entry e[32];
    size_t count = 0, i;
    char err[1024];
    int rc;

    if (open_io(disk, &g, &io) != 0)
        return 1;
    memset(&vc, 0, sizeof vc);
    vc.vars_path = vars_path;
    vc.backup_dir = ".";
    glue_vars_fill(&vc, &vars);
    tinyc_deploy_boot_query_options_defaults(&o);
    if (bios) {
        o.firmware = TINYC_DEPLOY_BIOS;
    } else {
        fill_identity(disk, &o.disk);
    }
    rc = tinyc_deploy_boot_query(&io, bios ? 0 : &vars, &o,
                                 e, 32, &count, err,
                                 sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fprintf(stderr, "query failed (%d): %s\n", rc,
                err);
        glue_close(g);
        return 1;
    }
    for (i = 0; i < count; i++) {
        if (e[i].kind == TINYC_DEPLOY_ENTRY_REGISTERED)
            printf("REG num=%u label=%s active=%d "
                   "path=%s part=%d pos=%d default=%d\n",
                   e[i].boot_num, e[i].label,
                   e[i].active, e[i].path,
                   e[i].partition, e[i].order_pos,
                   e[i].is_default);
        else if (e[i].kind == TINYC_DEPLOY_ENTRY_FILE)
            printf("FILE path=%s part=%d\n", e[i].path,
                   e[i].partition);
        else
            printf("BIOS part=%d default=%d\n",
                   e[i].partition, e[i].is_default);
    }
    glue_close(g);
    return 0;
}

static void fill_vars(struct vars_ovmf_ctx *vc,
                      struct tinyc_deploy_vars *vars,
                      const char *vars_path,
                      const char *backup_dir)
{
    memset(vc, 0, sizeof *vc);
    vc->vars_path = vars_path;
    vc->backup_dir = backup_dir;
    glue_vars_fill(vc, vars);
}

static int do_apply_multi(const char *disk,
                          const char *vars_path,
                          const char *backup_dir)
{
    struct deploy_glue *g = 0;
    struct tinyc_deploy_io io;
    struct vars_ovmf_ctx vc;
    struct tinyc_deploy_vars vars;
    struct tinyc_deploy_boot_options bo;
    struct tinyc_deploy_boot_ref keep[3], order[4],
        dflt;
    char err[1024];
    int rc;

    if (open_io(disk, &g, &io) != 0)
        return 1;
    tinyc_deploy_boot_options_defaults(&bo);
    fill_identity(disk, &bo.disk);
    fill_vars(&vc, &vars, vars_path, backup_dir);
    bo.vars = &vars;

    memset(keep, 0, sizeof keep);
    keep[0].kind = TINYC_DEPLOY_REF_PATH;
    keep[0].path = "\\EFI\\ubuntu\\shimx64.efi";
    keep[1].kind = TINYC_DEPLOY_REF_BOOTNUM;
    keep[1].boot_num = 1;
    keep[2].kind = TINYC_DEPLOY_REF_PATH;
    keep[2].path = "\\EFI\\RESCUE\\RESCUE.EFI";
    bo.keep = keep;
    bo.keep_count = 3;

    memset(order, 0, sizeof order);
    order[0].kind = TINYC_DEPLOY_REF_BOOTNUM;
    order[0].boot_num = 1;
    order[1].kind = TINYC_DEPLOY_REF_UNIT;
    order[2].kind = TINYC_DEPLOY_REF_BOOTNUM;
    order[2].boot_num = 0;
    order[3].kind = TINYC_DEPLOY_REF_PATH;
    order[3].path = "\\EFI\\RESCUE\\RESCUE.EFI";
    bo.order = order;
    bo.order_count = 4;

    memset(&dflt, 0, sizeof dflt);
    dflt.kind = TINYC_DEPLOY_REF_BOOTNUM;
    dflt.boot_num = 1;
    bo.default_entry = &dflt;

    rc = tinyc_deploy_boot_apply(&io, &bo, err,
                                 sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fprintf(stderr, "apply-multi failed (%d): %s\n",
                rc, err);
        glue_close(g);
        return 1;
    }
    printf("APPLY-OK multi\n");
    glue_close(g);
    return 0;
}

static int do_apply_single(const char *disk,
                           const char *vars_path,
                           const char *backup_dir)
{
    struct deploy_glue *g = 0;
    struct tinyc_deploy_io io;
    struct vars_ovmf_ctx vc;
    struct tinyc_deploy_vars vars;
    struct tinyc_deploy_boot_options bo;
    char err[1024];
    int rc;

    if (open_io(disk, &g, &io) != 0)
        return 1;
    tinyc_deploy_boot_options_defaults(&bo);
    fill_identity(disk, &bo.disk);
    fill_vars(&vc, &vars, vars_path, backup_dir);
    bo.vars = &vars;
    bo.mode = TINYC_DEPLOY_BOOT_SINGLE;
    rc = tinyc_deploy_boot_apply(&io, &bo, err,
                                 sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fprintf(stderr, "apply-single failed (%d): %s\n",
                rc, err);
        glue_close(g);
        return 1;
    }
    printf("APPLY-OK single\n");
    glue_close(g);
    return 0;
}

static int do_restore(const char *vars_path,
                      const char *backup_dir,
                      const char *name)
{
    struct vars_ovmf_ctx vc;
    struct tinyc_deploy_vars vars;
    uint32_t num = 0;
    char err[1024];
    int rc;

    fill_vars(&vc, &vars, vars_path, backup_dir);
    rc = tinyc_deploy_boot_restore(&vars, name, &num,
                                   err, sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fprintf(stderr, "restore failed (%d): %s\n", rc,
                err);
        return 1;
    }
    printf("RESTORE-OK num=%u\n", num);
    return 0;
}

static int do_deploy(const char *disk,
                     const char *vars_path,
                     const char *backup_dir,
                     const char *stub, const char *payload)
{
    struct deploy_glue *g = 0;
    struct tinyc_deploy_io io;
    struct vars_ovmf_ctx vc;
    struct tinyc_deploy_vars vars;
    struct tinyc_deploy_partition_options o;
    struct tinyc_deploy_boot_options bo;
    struct tinyc_deploy_boot_ref keep[1], order[2],
        dflt;
    char err[1024];
    int rc;

    if (glue_open_target(&g, disk, -1) != 0) {
        fprintf(stderr, "cannot open disk %s\n", disk);
        return 1;
    }
    glue_add_source(g, stub);
    glue_add_source(g, payload);
    glue_add_source(g, 0);
    glue_add_source(g, 0);
    glue_fill_io(g, &io);

    tinyc_deploy_boot_options_defaults(&bo);
    fill_identity(disk, &bo.disk);
    fill_vars(&vc, &vars, vars_path, backup_dir);
    bo.vars = &vars;
    memset(keep, 0, sizeof keep);
    keep[0].kind = TINYC_DEPLOY_REF_BOOTNUM;
    keep[0].boot_num = 0;
    bo.keep = keep;
    bo.keep_count = 1;
    memset(order, 0, sizeof order);
    order[0].kind = TINYC_DEPLOY_REF_UNIT;
    order[1].kind = TINYC_DEPLOY_REF_BOOTNUM;
    order[1].boot_num = 0;
    bo.order = order;
    bo.order_count = 2;
    memset(&dflt, 0, sizeof dflt);
    dflt.kind = TINYC_DEPLOY_REF_UNIT;
    bo.default_entry = &dflt;

    tinyc_deploy_partition_options_defaults(&o);
    o.firmware = TINYC_DEPLOY_UEFI;
    o.policy = TINYC_DEPLOY_COEXIST;
    o.partition = 1;
    o.boot = &bo;
    rc = tinyc_deploy_partition(&io, &o, err, sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fprintf(stderr, "deploy failed (%d): %s\n", rc,
                err);
        glue_close(g);
        return 1;
    }
    printf("DEPLOY-OK with-boot\n");
    glue_close(g);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "query") == 0 &&
        argc == 4)
        return do_query(argv[2], argv[3], 0);
    if (argc >= 2 && strcmp(argv[1], "query-bios") == 0 &&
        argc == 3)
        return do_query(argv[2], 0, 1);
    if (argc >= 2 &&
        strcmp(argv[1], "apply-multi") == 0 && argc == 5)
        return do_apply_multi(argv[2], argv[3], argv[4]);
    if (argc >= 2 &&
        strcmp(argv[1], "apply-single") == 0 &&
        argc == 5)
        return do_apply_single(argv[2], argv[3], argv[4]);
    if (argc >= 2 && strcmp(argv[1], "restore") == 0 &&
        argc == 5)
        return do_restore(argv[2], argv[3], argv[4]);
    if (argc >= 2 && strcmp(argv[1], "deploy") == 0 &&
        argc == 7)
        return do_deploy(argv[2], argv[3], argv[4],
                         argv[5], argv[6]);
    fprintf(stderr,
            "usage: deployboot <query|query-bios|"
            "apply-multi|apply-single|restore|deploy> "
            "...\n");
    return 2;
}
