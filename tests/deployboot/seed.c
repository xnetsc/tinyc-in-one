/* seed.c - the fixture's seeding application.  Booted
 * once from the fallback path of a throwaway copy of
 * the fixture disk (same partition table, same ESP
 * geometry), it registers the disk's pre-existing
 * Linux-style boot entries in the real firmware
 * variable store, exactly the way an OS installer's
 * efibootmgr pass leaves them:
 *
 *   Boot0000  "LINUX-A"  \EFI\ubuntu\shimx64.efi
 *   Boot0001  "LINUX-B"  \EFI\ubuntu\grubx64.efi
 *   BootOrder [0, 1]
 *
 * The load options are built in the shape grub-install
 * writes: attributes with only the ACTIVE flag, the
 * label, an HD device path node for the ESP (MBR
 * signature form - the fixture disk is MBR), a file
 * path node, the end node.  The VARS file this leaves
 * behind is the suite's pristine variable store; every
 * leg starts from a copy of it.
 *
 * The partition geometry arrives as -D defines from
 * the harness so the seed and the fixture builder
 * cannot drift apart. */
#include "efi_min.h"

#ifndef SEED_SIG
#define SEED_SIG 0x27500001u
#endif
#ifndef SEED_LBA
#define SEED_LBA 2048u
#endif
#ifndef SEED_SECS
#define SEED_SECS 65536u
#endif

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void wr64(uint8_t *p, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

/* one load option for (label, path) on the fixture
 * ESP; returns the byte count */
static UINTN build_option(uint8_t *out, const char *label,
                          const char *path)
{
    uint8_t *w = out;
    size_t llen = 0, plen = 0, i;
    uint16_t dplen;
    while (label[llen])
        llen++;
    while (path[plen])
        plen++;
    dplen = (uint16_t)(42 + (4 + 2 * (plen + 1)) + 4);
    wr32(w, 1);                 /* LOAD_OPTION_ACTIVE */
    wr16(w + 4, dplen);
    w += 6;
    for (i = 0; i < llen; i++) {
        wr16(w, (uint8_t)label[i]);
        w += 2;
    }
    wr16(w, 0);
    w += 2;
    w[0] = 4; w[1] = 1;         /* media HD */
    wr16(w + 2, 42);
    wr32(w + 4, 1);             /* partition 1 */
    wr64(w + 8, SEED_LBA);
    wr64(w + 16, SEED_SECS);
    wr32(w + 24, SEED_SIG);     /* the MBR signature,
                                   * rest zero */
    for (i = 28; i < 40; i++)
        w[i] = 0;
    w[40] = 1;                  /* partition format MBR */
    w[41] = 1;                  /* signature type MBR */
    w += 42;
    w[0] = 4; w[1] = 4;         /* media file path */
    wr16(w + 2, (uint16_t)(4 + 2 * (plen + 1)));
    w += 4;
    for (i = 0; i < plen; i++) {
        wr16(w, (uint8_t)path[i]);
        w += 2;
    }
    wr16(w, 0);
    w += 2;
    w[0] = 0x7F; w[1] = 0xFF;   /* end */
    wr16(w + 2, 4);
    w += 4;
    return (UINTN)(w - out);
}

static void name16(CHAR16 *out, const char *s)
{
    while (*s)
        *out++ = (CHAR16)(uint8_t)*s++;
    *out = 0;
}

EFI_STATUS efi_main(EFI_HANDLE image,
                    EFI_SYSTEM_TABLE *st)
{
    EFI_RUNTIME_SERVICES *rt = st->RuntimeServices;
    EFI_GUID guid = EFI_GLOBAL_GUID;
    uint8_t buf[512];
    CHAR16 name[16];
    UINTN n;
    EFI_STATUS rc;
    (void)image;

    n = build_option(buf, "LINUX-A",
                     "\\EFI\\ubuntu\\shimx64.efi");
    name16(name, "Boot0000");
    rc = rt->SetVariable(name, &guid, EFI_VAR_ATTRS, n,
                         buf);
    if (rc != 0) {
        serial_puts("SEED-FAIL Boot0000\r\n");
        rt->ResetSystem(2, 0, 0, 0);
        return rc;
    }
    n = build_option(buf, "LINUX-B",
                     "\\EFI\\ubuntu\\grubx64.efi");
    name16(name, "Boot0001");
    rc = rt->SetVariable(name, &guid, EFI_VAR_ATTRS, n,
                         buf);
    if (rc != 0) {
        serial_puts("SEED-FAIL Boot0001\r\n");
        rt->ResetSystem(2, 0, 0, 0);
        return rc;
    }
    {
        uint16_t order[2];
        order[0] = 0;
        order[1] = 1;
        name16(name, "BootOrder");
        rc = rt->SetVariable(name, &guid, EFI_VAR_ATTRS,
                             sizeof order, order);
        if (rc != 0) {
            serial_puts("SEED-FAIL BootOrder\r\n");
            rt->ResetSystem(2, 0, 0, 0);
            return rc;
        }
    }
    serial_puts("SEED-DONE\r\n");
    rt->ResetSystem(2, 0, 0, 0);   /* EfiResetShutdown */
    return 0;
}
