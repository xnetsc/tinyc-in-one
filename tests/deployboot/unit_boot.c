/* unit_boot.c - byte-level and contract tests for the
 * boot entry surface, run on the host against the
 * seeded fixture: the variables in the seeded VARS
 * file were written by the real firmware (seed.c ran
 * under OVMF), so the parse side is replayed against
 * genuine store bytes, and the negative cases check
 * that bad caller input fails by name.
 *
 *   unit_boot <disk> <vars> <backupdir> <biosdisk>
 *             <biospart-a> <biospart-b> <stub> <payload>
 *
 * <disk>/<vars> are scratch copies the test may
 * mutate; <biosdisk> is a bare MBR fixture for the
 * BIOS query; <biospart-a/b> are scratch BIOS
 * deployment disks for the BIOS settlement cases.
 * Prints one "ok:" line per case and UNIT-OK at the
 * end; any failure exits nonzero with the case named.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tinycdeploy.h"
#include "glue.h"
#include "glue_vars.h"

/* the fixture geometry, shared with seed.c and
 * make_fixture.py through the harness's -D defines */
#ifndef SEED_SIG
#define SEED_SIG 0x27500001u
#endif
#ifndef SEED_LBA
#define SEED_LBA 2048u
#endif
#ifndef SEED_SECS
#define SEED_SECS 65536u
#endif

static int failures = 0;

static void ok(const char *what)
{
    printf("ok: %s\n", what);
}

static void fail(const char *what, const char *detail)
{
    printf("FAIL: %s: %s\n", what, detail);
    failures++;
}

static int err_has(const char *err, const char *needle)
{
    return strstr(err, needle) != 0;
}

static void fill_identity(struct tinyc_deploy_disk_id *d)
{
    memset(d, 0, sizeof *d);
    d->kind = TINYC_DEPLOY_DISK_MBR;
    d->disk_signature = SEED_SIG;
    d->partition = 1;
}

/* ---- a tiny in-memory variable store for the torn
 * variable case ---- */
struct fake_var {
    char name[16];
    uint32_t attrs;
    uint8_t bytes[512];
    size_t size;
};

static struct fake_var fake_store[8];
static int fake_n;

static int fake_get(void *ctx, const uint8_t guid[16],
                    const char *name, uint32_t *attrs_out,
                    void *buf, size_t *size_io)
{
    int i;
    (void)ctx;
    (void)guid;
    for (i = 0; i < fake_n; i++) {
        if (strcmp(fake_store[i].name, name) == 0) {
            if (attrs_out)
                *attrs_out = fake_store[i].attrs;
            if (!buf) {
                *size_io = fake_store[i].size;
                return 0;
            }
            if (*size_io < fake_store[i].size) {
                *size_io = fake_store[i].size;
                return -1;
            }
            memcpy(buf, fake_store[i].bytes,
                   fake_store[i].size);
            *size_io = fake_store[i].size;
            return 0;
        }
    }
    return 1;
}

static int fake_set(void *ctx, const uint8_t guid[16],
                    const char *name, uint32_t attrs,
                    const void *buf, size_t size)
{
    int i;
    (void)ctx;
    (void)guid;
    for (i = 0; i < fake_n; i++)
        if (strcmp(fake_store[i].name, name) == 0)
            break;
    if (i == fake_n)
        fake_n++;
    strcpy(fake_store[i].name, name);
    fake_store[i].attrs = attrs;
    memcpy(fake_store[i].bytes, buf, size);
    fake_store[i].size = size;
    return 0;
}

static int fake_delete(void *ctx, const uint8_t guid[16],
                       const char *name)
{
    int i;
    (void)ctx;
    (void)guid;
    for (i = 0; i < fake_n; i++)
        if (strcmp(fake_store[i].name, name) == 0) {
            memmove(&fake_store[i], &fake_store[i + 1],
                    (size_t)(fake_n - i - 1) *
                        sizeof fake_store[0]);
            fake_n--;
            return 0;
        }
    return 1;
}

static int fake_next(void *ctx, const uint8_t guid[16],
                     char *name, size_t cap)
{
    int i;
    (void)ctx;
    (void)guid;
    if (name[0] == 0) {
        if (fake_n == 0)
            return 1;
        if (strlen(fake_store[0].name) + 1 > cap)
            return -1;
        strcpy(name, fake_store[0].name);
        return 0;
    }
    for (i = 0; i + 1 < fake_n; i++)
        if (strcmp(fake_store[i].name, name) == 0) {
            if (strlen(fake_store[i + 1].name) + 1 > cap)
                return -1;
            strcpy(name, fake_store[i + 1].name);
            return 0;
        }
    return 1;
}

/* build a load option in seed.c's shape */
static void uwr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void uwr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void uwr64(uint8_t *p, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

static size_t build_option(uint8_t *out, const char *label,
                           const char *path)
{
    uint8_t *w = out;
    size_t llen = strlen(label), plen = strlen(path), i;
    uint16_t dplen =
        (uint16_t)(42 + (4 + 2 * (plen + 1)) + 4);
    uwr32(w, 1);
    uwr16(w + 4, dplen);
    w += 6;
    for (i = 0; i < llen; i++) {
        uwr16(w, (uint8_t)label[i]);
        w += 2;
    }
    uwr16(w, 0);
    w += 2;
    w[0] = 4; w[1] = 1;
    uwr16(w + 2, 42);
    uwr32(w + 4, 1);
    uwr64(w + 8, SEED_LBA);
    uwr64(w + 16, SEED_SECS);
    uwr32(w + 24, SEED_SIG);
    for (i = 28; i < 40; i++)
        w[i] = 0;
    w[40] = 1;
    w[41] = 1;
    w += 42;
    w[0] = 4; w[1] = 4;
    uwr16(w + 2, (uint16_t)(4 + 2 * (plen + 1)));
    w += 4;
    for (i = 0; i < plen; i++) {
        uwr16(w, (uint8_t)path[i]);
        w += 2;
    }
    uwr16(w, 0);
    w += 2;
    w[0] = 0x7F; w[1] = 0xFF;
    uwr16(w + 2, 4);
    w += 4;
    return (size_t)(w - out);
}

static struct deploy_glue *open_disk(const char *path,
                                     struct tinyc_deploy_io *io)
{
    struct deploy_glue *g = 0;
    if (glue_open_target(&g, path, -1) != 0)
        return 0;
    glue_fill_io(g, io);
    return g;
}

int main(int argc, char **argv)
{
    const char *disk, *vars_path, *backup_dir, *biosdisk;
    const char *bios_a, *bios_b, *stub, *payload;
    struct deploy_glue *g;
    struct tinyc_deploy_io io;
    struct vars_ovmf_ctx vc;
    struct tinyc_deploy_vars vars;
    struct tinyc_deploy_boot_query_options qo;
    struct tinyc_deploy_boot_entry e[16];
    size_t count = 0;
    char err[1024];
    int rc;

    if (argc != 9) {
        fprintf(stderr,
                "usage: unit_boot <disk> <vars> "
                "<backupdir> <biosdisk> <biospart-a> "
                "<biospart-b> <stub> <payload>\n");
        return 2;
    }
    disk = argv[1];
    vars_path = argv[2];
    backup_dir = argv[3];
    biosdisk = argv[4];
    bios_a = argv[5];
    bios_b = argv[6];
    stub = argv[7];
    payload = argv[8];

    g = open_disk(disk, &io);
    if (!g) {
        fprintf(stderr, "cannot open disk %s\n", disk);
        return 1;
    }
    memset(&vc, 0, sizeof vc);
    vc.vars_path = vars_path;
    vc.backup_dir = backup_dir;
    glue_vars_fill(&vc, &vars);
    tinyc_deploy_boot_query_options_defaults(&qo);
    fill_identity(&qo.disk);

    /* 1: the seeded store replays: two registered
     * entries with their labels, paths and positions,
     * and the three unregistered files, the long-named
     * one first in path order */
    rc = tinyc_deploy_boot_query(&io, &vars, &qo, e, 16,
                                 &count, err, sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fail("query seeded store", err);
    } else if (count != 5) {
        char d[64];
        snprintf(d, sizeof d, "count %lu, want 5",
                 (unsigned long)count);
        fail("query seeded store", d);
    } else if (e[0].kind != TINYC_DEPLOY_ENTRY_REGISTERED ||
               e[0].boot_num != 0 ||
               strcmp(e[0].label, "LINUX-A") != 0 ||
               strcmp(e[0].path,
                      "\\EFI\\ubuntu\\shimx64.efi") != 0 ||
               e[0].order_pos != 0 ||
               !e[0].is_default || !e[0].active ||
               e[1].kind != TINYC_DEPLOY_ENTRY_REGISTERED ||
               e[1].boot_num != 1 ||
               strcmp(e[1].label, "LINUX-B") != 0 ||
               e[1].order_pos != 1 || e[1].is_default ||
               e[2].kind != TINYC_DEPLOY_ENTRY_FILE ||
               strcmp(e[2].path,
                      "\\EFI\\diagnostics\\"
                      "memory-test.efi") != 0 ||
               e[3].kind != TINYC_DEPLOY_ENTRY_FILE ||
               strcmp(e[3].path,
                      "\\EFI\\RESCUE\\RESCUE.EFI") != 0 ||
               e[4].kind != TINYC_DEPLOY_ENTRY_FILE ||
               strcmp(e[4].path,
                      "\\EFI\\TINYC\\BOOTX64.EFI") != 0) {
        fail("query seeded store",
             "entry fields differ from the seeded "
             "facts");
    } else {
        ok("query replays the firmware-written store");
    }

    /* 2: counting without a buffer, and the space
     * failure naming both numbers */
    count = 0;
    rc = tinyc_deploy_boot_query(&io, &vars, &qo, 0, 0,
                                 &count, err, sizeof err);
    if (rc == TINYC_DEPLOY_OK && count == 5)
        ok("query counts with a NULL buffer");
    else
        fail("query counts with a NULL buffer", err);
    count = 0;
    rc = tinyc_deploy_boot_query(&io, &vars, &qo, e, 2,
                                 &count, err, sizeof err);
    if (rc == TINYC_DEPLOY_E_SPACE && count == 5 &&
        err_has(err, "holds 2") && err_has(err, "has 5"))
        ok("query space failure names both counts");
    else
        fail("query space failure names both counts",
             err);

    /* 3: a wrong identity is refused against the
     * disk's own bytes; a GPT identity against an MBR
     * disk likewise */
    qo.disk.disk_signature ^= 1;
    rc = tinyc_deploy_boot_query(&io, &vars, &qo, e, 16,
                                 &count, err, sizeof err);
    if (rc == TINYC_DEPLOY_E_FORMAT &&
        err_has(err, "different disk"))
        ok("query refuses a foreign disk signature");
    else
        fail("query refuses a foreign disk signature",
             err);
    qo.disk.kind = TINYC_DEPLOY_DISK_GPT;
    memset(qo.disk.part_guid, 0x5A,
           sizeof qo.disk.part_guid);
    rc = tinyc_deploy_boot_query(&io, &vars, &qo, e, 16,
                                 &count, err, sizeof err);
    if (rc == TINYC_DEPLOY_E_FORMAT &&
        err_has(err, "no GPT header"))
        ok("query refuses a GPT identity on an MBR "
           "disk");
    else
        fail("query refuses a GPT identity on an MBR "
             "disk", err);
    tinyc_deploy_boot_query_options_defaults(&qo);
    fill_identity(&qo.disk);

    /* 4: boot management without variable callbacks
     * fails by name */
    {
        struct tinyc_deploy_boot_options bo;
        tinyc_deploy_boot_options_defaults(&bo);
        fill_identity(&bo.disk);
        rc = tinyc_deploy_boot_apply(&io, &bo, err,
                                     sizeof err);
        if (rc == TINYC_DEPLOY_E_ARG &&
            err_has(err, "variable callbacks"))
            ok("apply without variable callbacks "
               "fails by name");
        else
            fail("apply without variable callbacks "
                 "fails by name", err);
    }

    /* 5..7: caller input errors, each named.  These
     * run against the seeded store; none of them may
     * mutate it (the checks precede mutation), which
     * case 8 verifies by querying again. */
    {
        struct tinyc_deploy_boot_options bo;
        struct tinyc_deploy_boot_ref keep[1];
        tinyc_deploy_boot_options_defaults(&bo);
        fill_identity(&bo.disk);
        bo.vars = &vars;
        memset(keep, 0, sizeof keep);
        keep[0].kind = TINYC_DEPLOY_REF_BOOTNUM;
        keep[0].boot_num = 7;
        bo.keep = keep;
        bo.keep_count = 1;
        rc = tinyc_deploy_boot_apply(&io, &bo, err,
                                     sizeof err);
        if (rc == TINYC_DEPLOY_E_ARG &&
            err_has(err, "Boot0007"))
            ok("keep naming a missing entry fails by "
               "name");
        else
            fail("keep naming a missing entry fails "
                 "by name", err);
    }
    {
        struct tinyc_deploy_boot_options bo;
        struct tinyc_deploy_boot_ref order[3], dflt;
        tinyc_deploy_boot_options_defaults(&bo);
        fill_identity(&bo.disk);
        bo.vars = &vars;
        memset(order, 0, sizeof order);
        order[0].kind = TINYC_DEPLOY_REF_UNIT;
        order[1].kind = TINYC_DEPLOY_REF_BOOTNUM;
        order[1].boot_num = 0;
        order[2].kind = TINYC_DEPLOY_REF_BOOTNUM;
        order[2].boot_num = 1;
        bo.order = order;
        bo.order_count = 3;
        memset(&dflt, 0, sizeof dflt);
        dflt.kind = TINYC_DEPLOY_REF_BOOTNUM;
        dflt.boot_num = 1;
        bo.default_entry = &dflt;
        rc = tinyc_deploy_boot_apply(&io, &bo, err,
                                     sizeof err);
        if (rc == TINYC_DEPLOY_E_ARG &&
            err_has(err, "not the first"))
            ok("default outside the order head fails "
               "by name");
        else
            fail("default outside the order head "
                 "fails by name", err);
        bo.order_count = 2;
        bo.default_entry = 0;
        rc = tinyc_deploy_boot_apply(&io, &bo, err,
                                     sizeof err);
        if (rc == TINYC_DEPLOY_E_ARG &&
            err_has(err, "names 2 entries") &&
            err_has(err, "has 3"))
            ok("order/result mismatch fails by name");
        else
            fail("order/result mismatch fails by "
                 "name", err);
    }
    {
        struct tinyc_deploy_boot_options bo;
        tinyc_deploy_boot_options_defaults(&bo);
        fill_identity(&bo.disk);
        bo.vars = &vars;
        bo.mode = TINYC_DEPLOY_BOOT_SINGLE;
        bo.keep_count = 1;
        bo.keep = (struct tinyc_deploy_boot_ref[1]){
            { TINYC_DEPLOY_REF_BOOTNUM, 0, "" }
        };
        rc = tinyc_deploy_boot_apply(&io, &bo, err,
                                     sizeof err);
        if (rc == TINYC_DEPLOY_E_ARG &&
            err_has(err, "BOOT_SINGLE"))
            ok("single mode with a keep set fails by "
               "name");
        else
            fail("single mode with a keep set fails "
                 "by name", err);
    }

    /* 8: the store is untouched by the failed calls */
    count = 0;
    rc = tinyc_deploy_boot_query(&io, &vars, &qo, e, 16,
                                 &count, err, sizeof err);
    if (rc == TINYC_DEPLOY_OK && count == 5 &&
        e[0].boot_num == 0 && e[1].boot_num == 1)
        ok("failed applies changed nothing");
    else
        fail("failed applies changed nothing", err);

    /* 9: a torn variable is a fact, not a failure:
     * the in-memory store holds one valid entry for
     * this disk, one truncated variable and an order
     * naming both; the query lists only the valid
     * one (plus this disk's files) */
    {
        struct tinyc_deploy_vars fv;
        struct tinyc_deploy_boot_entry fe[16];
        size_t fcount = 0;
        memset(&fv, 0, sizeof fv);
        fv.ctx = 0;
        fv.var_get = fake_get;
        fv.var_set = fake_set;
        fv.var_delete = fake_delete;
        fv.var_next = fake_next;
        fake_n = 0;
        strcpy(fake_store[0].name, "Boot0000");
        fake_store[0].attrs = 7;
        fake_store[0].size =
            build_option(fake_store[0].bytes, "LINUX-A",
                         "\\EFI\\ubuntu\\shimx64.efi");
        strcpy(fake_store[1].name, "Boot0003");
        fake_store[1].attrs = 7;
        fake_store[1].bytes[0] = 1;
        fake_store[1].bytes[1] = 0;
        fake_store[1].bytes[2] = 0;
        fake_store[1].size = 3;      /* torn */
        strcpy(fake_store[2].name, "BootOrder");
        fake_store[2].attrs = 7;
        fake_store[2].bytes[0] = 3;
        fake_store[2].bytes[1] = 0;
        fake_store[2].bytes[2] = 0;
        fake_store[2].bytes[3] = 0;
        fake_store[2].size = 4;
        fake_n = 3;
        rc = tinyc_deploy_boot_query(&io, &fv, &qo, fe,
                                     16, &fcount, err,
                                     sizeof err);
        /* one registered entry, and the four files no
         * managed entry points at (grub's entry is
         * absent from this store) */
        if (rc == TINYC_DEPLOY_OK && fcount == 5 &&
            fe[0].kind == TINYC_DEPLOY_ENTRY_REGISTERED &&
            fe[0].boot_num == 0 && fe[0].order_pos == 1)
            ok("a torn variable is skipped, not "
               "fatal");
        else
            fail("a torn variable is skipped, not "
                 "fatal", err);
    }

    /* 10: single mode backs the dropped entries up
     * byte for byte, and restore brings them back;
     * a second restore of the same number is refused
     * with the occupant named */
    {
        struct tinyc_deploy_boot_options bo;
        uint8_t before[512];
        size_t bsz = 0;
        uint32_t bat = 0;
        uint8_t guid[16] = {
            0x61, 0xDF, 0xE4, 0x8B, 0xCA, 0x93, 0xD2,
            0x11, 0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03,
            0x2B, 0x8C
        };
        if (vars.var_get(vars.ctx, guid, "Boot0000",
                         &bat, 0, &bsz) != 0 ||
            vars.var_get(vars.ctx, guid, "Boot0000",
                         &bat, before, &bsz) != 0) {
            fail("single-mode backup round trip",
                 "cannot read the seeded Boot0000");
        } else {
            tinyc_deploy_boot_options_defaults(&bo);
            fill_identity(&bo.disk);
            bo.vars = &vars;
            bo.mode = TINYC_DEPLOY_BOOT_SINGLE;
            rc = tinyc_deploy_boot_apply(&io, &bo, err,
                                         sizeof err);
            if (rc != TINYC_DEPLOY_OK) {
                fail("single-mode backup round trip",
                     err);
            } else {
                /* the backup blob: header, then the
                 * seeded bytes verbatim */
                uint8_t blob[600];
                size_t zsz = 0;
                uint32_t num = 0xFFFF;
                if (vars.backup_read(vars.ctx,
                                     "BOOT0000", 0,
                                     &zsz) != 0 ||
                    zsz != 24 + bsz ||
                    vars.backup_read(vars.ctx,
                                     "BOOT0000", blob,
                                     &zsz) != 0 ||
                    memcmp(blob, "TYCBK01\0", 8) != 0 ||
                    memcmp(blob + 24, before, bsz) != 0)
                    fail("single-mode backup round "
                         "trip",
                         "backup bytes differ from "
                         "the seeded variable");
                else
                    ok("single mode backs entries up "
                       "byte for byte");
                rc = tinyc_deploy_boot_restore(
                    &vars, "BOOT0001", &num, err,
                    sizeof err);
                if (rc != TINYC_DEPLOY_OK || num != 1)
                    fail("restore of a backed-up "
                         "entry", err);
                else
                    ok("restore brings a backed-up "
                       "entry back");
                rc = tinyc_deploy_boot_restore(
                    &vars, "BOOT0000", &num, err,
                    sizeof err);
                if (rc != TINYC_DEPLOY_OK || num != 0)
                    fail("restore of the second "
                         "backed-up entry", err);
                else {
                    rc = tinyc_deploy_boot_restore(
                        &vars, "BOOT0000", &num, err,
                        sizeof err);
                    if (rc == TINYC_DEPLOY_E_FORMAT &&
                        err_has(err, "LINUX-A"))
                        ok("restore over a live "
                           "number names the "
                           "occupant");
                    else
                        fail("restore over a live "
                             "number names the "
                             "occupant", err);
                }
            }
        }
    }

    /* 11: the BIOS query is the partition-table view */
    {
        struct deploy_glue *bg;
        struct tinyc_deploy_io bio;
        struct tinyc_deploy_boot_query_options bqo;
        bg = open_disk(biosdisk, &bio);
        if (!bg) {
            fail("BIOS query", "cannot open the BIOS "
                               "fixture");
        } else {
            tinyc_deploy_boot_query_options_defaults(
                &bqo);
            bqo.firmware = TINYC_DEPLOY_BIOS;
            count = 0;
            rc = tinyc_deploy_boot_query(&bio, 0, &bqo,
                                         e, 16, &count,
                                         err, sizeof err);
            if (rc == TINYC_DEPLOY_OK && count == 2 &&
                e[0].kind == TINYC_DEPLOY_ENTRY_BIOS_PART &&
                e[0].partition == 1 &&
                !e[0].is_default &&
                e[1].partition == 2 && e[1].is_default)
                ok("BIOS query reports the active "
                   "flag");
            else
                fail("BIOS query reports the active "
                     "flag", err);
            glue_close(bg);
        }
    }

    /* 12: the BIOS settlement: default_partition is
     * honoured, variable callbacks are refused by
     * name */
    {
        struct deploy_glue *bg;
        struct tinyc_deploy_io bio;
        struct tinyc_deploy_partition_options po;
        struct tinyc_deploy_boot_options bo;
        unsigned char mbr[512];
        FILE *f;

        bg = open_disk(bios_a, &bio);
        if (!bg) {
            fail("BIOS settlement", "cannot open BIOS "
                                    "disk A");
        } else {
            glue_add_source(bg, stub);
            glue_add_source(bg, payload);
            glue_add_source(bg, 0);
            glue_add_source(bg, 0);
            tinyc_deploy_boot_options_defaults(&bo);
            bo.default_partition = 1;
            tinyc_deploy_partition_options_defaults(
                &po);
            po.firmware = TINYC_DEPLOY_BIOS;
            po.policy = TINYC_DEPLOY_COEXIST;
            po.partition = 2;
            po.boot = &bo;
            rc = tinyc_deploy_partition(&bio, &po, err,
                                        sizeof err);
            glue_close(bg);
            f = fopen(bios_a, "rb");
            if (f) {
                if (fread(mbr, 1, 512, f) != 512)
                    mbr[446] = 0xFF;
                fclose(f);
            }
            if (rc == TINYC_DEPLOY_OK &&
                mbr[446] == 0x80 && mbr[462] == 0x00)
                ok("BIOS settlement moves the active "
                   "flag to the named partition");
            else
                fail("BIOS settlement moves the "
                     "active flag to the named "
                     "partition", err);
        }
        bg = open_disk(bios_b, &bio);
        if (!bg) {
            fail("BIOS settlement refusal",
                 "cannot open BIOS disk B");
        } else {
            glue_add_source(bg, stub);
            glue_add_source(bg, payload);
            glue_add_source(bg, 0);
            glue_add_source(bg, 0);
            tinyc_deploy_boot_options_defaults(&bo);
            bo.vars = &vars;   /* refused under BIOS */
            tinyc_deploy_partition_options_defaults(
                &po);
            po.firmware = TINYC_DEPLOY_BIOS;
            po.policy = TINYC_DEPLOY_COEXIST;
            po.partition = 2;
            po.boot = &bo;
            rc = tinyc_deploy_partition(&bio, &po, err,
                                        sizeof err);
            glue_close(bg);
            if (rc == TINYC_DEPLOY_E_ARG &&
                err_has(err, "no variable store"))
                ok("BIOS settlement refuses variable "
                   "callbacks by name");
            else
                fail("BIOS settlement refuses "
                     "variable callbacks by name",
                     err);
        }
    }

    glue_close(g);
    if (failures) {
        printf("UNIT: %d FAILURES\n", failures);
        return 1;
    }
    printf("UNIT-OK\n");
    return 0;
}
