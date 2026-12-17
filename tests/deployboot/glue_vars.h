/* glue_vars.h - test-local caller glue for the boot
 * entry surface's variable callbacks: an offline editor
 * over an OVMF variable-store file (the VARS half of a
 * pflash pair), plus a backup directory on the host
 * filesystem.
 *
 * The store format is the firmware's own: an
 * AUTHENTICATED_VARIABLE_HEADER (60 bytes) per entry -
 * StartId 0x55AA, State, Attributes, MonotonicCount,
 * TimeStamp, PubKeyIndex, NameSize, DataSize,
 * VendorGuid - followed by the UCS-2 name and the data,
 * entries 4-byte aligned, free space 0xFF.  A live entry
 * has State 0x3F; the firmware marks replaced or deleted
 * entries 0x3C.  Appending a fresh entry with the
 * monotonic count and timestamp zeroed is what offline
 * variable editors (virt-fw-vars and kin) do, and the
 * firmware accepts it for the plain (non-authenticated-
 * write) boot variables this suite manages - the suite's
 * boot legs are the proof.
 */
#ifndef DEPLOYBOOT_GLUE_VARS_H
#define DEPLOYBOOT_GLUE_VARS_H

#include "tinycdeploy.h"

struct vars_ovmf_ctx {
    const char *vars_path;   /* the VARS file */
    const char *backup_dir;  /* backup files live here,
                                named exactly as the
                                library names them */
    unsigned char *store;    /* the whole file, loaded */
    size_t store_len;
    size_t entries_off;      /* first variable entry */
    size_t store_end;        /* end of the variable
                                store region */
    int loaded;
};

/* Fill a struct tinyc_deploy_vars over this context. */
void glue_vars_fill(struct vars_ovmf_ctx *c,
                    struct tinyc_deploy_vars *v);

#endif
