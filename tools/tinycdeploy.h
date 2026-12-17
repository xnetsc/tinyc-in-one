/* tinycdeploy.h - the deployment surface: a C function
 * interface, called from the user's own C program.
 *
 * Deployment moves bytes: a boot stub, a flat payload and,
 * when the payload uses the framework's service surface,
 * the service image that ships beside it in the package
 * environment.  This library computes where every byte
 * lands - partition tables, FAT volumes, file placement,
 * boot sectors - and nothing else.  It contains no OS
 * calls at all: it opens no file, reads no disk, writes
 * no disk, and calls no OS facility.  All IO flows through
 * the caller's callbacks (struct tinyc_deploy_io): the
 * caller implements reading, writing, capacity query and
 * flush with their own OS's means, against whatever the
 * target really is - a physical disk, a disk image file,
 * a memory buffer - and the library neither knows nor
 * cares which.  One deployment call drives the whole
 * sequence: the layout and every step's offset, order and
 * content are the library's logic, emitted in order
 * through the write callback; the caller never touches an
 * offset or a placement.
 *
 * This header is the whole interface, and it is one text
 * on every host and for every target: function
 * prototypes, option structures, enumerations and
 * semantics are identical everywhere, with no platform
 * variation of any kind.  The implementation is likewise
 * one portable C text - pure byte-layout computation over
 * the callbacks, no platform conditional compilation -
 * so the same inputs through the same callbacks produce
 * the same bytes on every host, by construction.  A
 * deployment target's architecture is an option value
 * (it selects the fallback stub file name); deploying any
 * architecture from any host is the normal case, because
 * deployment only moves bytes and never executes target
 * code.
 *
 * Two layers, as everywhere in this project:
 *
 *   low level - the operations themselves, each with its
 *     full option structure: tinyc_deploy_partition()
 *     deploys the unit into one partition of an existing
 *     disk (through the callbacks), tinyc_deploy_build_
 *     image() constructs a whole bootable disk image in a
 *     fresh target (through the callbacks), and
 *     tinyc_deploy_image_size() computes the capacity an
 *     image target must offer.  Options carry defaults
 *     (the *_defaults() initialisers) and every field may
 *     be overridden individually.
 *
 *   convenience - tinyc_deploy_partition_simple() and
 *     tinyc_deploy_image_simple(): one call, the defaults,
 *     built only from the low-level operations.
 *
 * Errors: every function returns TINYC_DEPLOY_OK (0) or a
 * negative TINYC_DEPLOY_E_* code, and when err is non-NULL
 * it also writes a description into the caller's buffer.
 * Errors about the caller's own inputs (the unit's files,
 * the disk's existing layout, the target's capacity) say
 * what was expected, what was found, and how to fix it;
 * library internals are never part of an error text.
 *
 * The implementation keeps its working state in one
 * internal context: calls are one at a time (a program
 * that deploys from several threads serialises the calls
 * itself).  This is a property of the surface, stated
 * here, not a platform difference.
 */
#ifndef TINYCDEPLOY_H
#define TINYCDEPLOY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- result codes ---- */
#define TINYC_DEPLOY_OK        0
#define TINYC_DEPLOY_E_ARG    (-1)  /* an argument or option is invalid */
#define TINYC_DEPLOY_E_IO     (-2)  /* a caller IO callback failed */
#define TINYC_DEPLOY_E_FORMAT (-3)  /* input bytes break the contract */
#define TINYC_DEPLOY_E_SPACE  (-4)  /* target or partition too small */
#define TINYC_DEPLOY_E_RANGE  (-5)  /* a placement leaves its bounds */

/* ---- enumerations (one set, every host) ---- */

/* the firmware the deployed unit boots through */
#define TINYC_DEPLOY_UEFI 1
#define TINYC_DEPLOY_BIOS 2

/* what happens to the disk's existing default boot:
 * COEXIST adds the unit and leaves the existing default
 * boot target untouched; OVERWRITE points the default at
 * this unit.  Neither deletes existing system data:
 * OVERWRITE renames the files it replaces to the same
 * name with a .BAK extension. */
#define TINYC_DEPLOY_COEXIST   1
#define TINYC_DEPLOY_OVERWRITE 2

/* the architecture the deployed unit targets; it selects
 * only names (the EFI fallback stub name), never code:
 * deployment moves bytes, so any host deploys any of
 * these. */
#define TINYC_DEPLOY_AARCH64 1
#define TINYC_DEPLOY_X86_64  2

/* ---- the caller's system-function callbacks ----
 *
 * The only IO channel the library has.  Every callback
 * returns 0 on success and nonzero on failure, and takes
 * the caller's own context pointer first.  What the
 * target is (a disk device, an image file, a buffer) and
 * where the sources live are sealed on the caller's
 * side.
 *
 *   target_read / target_write: the deployment target's
 *     bytes, at absolute byte offsets.  For partition
 *     deployment the target is the whole disk; for image
 *     construction it is the fresh image sink.
 *   target_size: the target's current capacity in bytes.
 *     Required for image construction (the library checks
 *     the capacity before writing); optional for
 *     partition deployment.
 *   target_flush: make the writes durable.  May be NULL,
 *     in which case no flush is requested; when present
 *     it is called once, at the end of a successful
 *     deployment.
 *   source_size / source_read: the unit's input bytes,
 *     addressed by source number (the TINYC_DEPLOY_SRC_*
 *     constants, and TINYC_DEPLOY_SRC_SEED0 + i for the
 *     image seeds).  The library asks for exactly the
 *     ranges it needs, in the order it needs them.
 */
struct tinyc_deploy_io {
    void *ctx;
    int (*target_read)(void *ctx, uint64_t off, void *buf,
                       size_t n);
    int (*target_write)(void *ctx, uint64_t off,
                        const void *buf, size_t n);
    int (*target_size)(void *ctx, uint64_t *bytes_out);
    int (*target_flush)(void *ctx);
    int (*source_size)(void *ctx, int src,
                       uint64_t *bytes_out);
    int (*source_read)(void *ctx, int src, uint64_t off,
                       void *buf, size_t n);
};

/* source numbers for source_size / source_read */
#define TINYC_DEPLOY_SRC_STUB     0
#define TINYC_DEPLOY_SRC_PAYLOAD  1
#define TINYC_DEPLOY_SRC_SVCIMG   2  /* may be absent (size 0) */
#define TINYC_DEPLOY_SRC_PEERPLAN 3  /* may be absent (size 0) */
#define TINYC_DEPLOY_SRC_SEED0    4  /* + i: image seed i */

/* ---- partition deployment (low level) ---- */

struct tinyc_deploy_boot_options;

struct tinyc_deploy_partition_options {
    int firmware;   /* TINYC_DEPLOY_UEFI or TINYC_DEPLOY_BIOS */
    int policy;     /* TINYC_DEPLOY_COEXIST or _OVERWRITE */
    int partition;  /* MBR partition number, 1..4 */
    /* Optional boot entry management (the section
     * "Boot entries" below): when non-NULL, the
     * deployment also settles the disk's firmware boot
     * entries through the variable callbacks the boot
     * options carry, after the unit's files are placed.
     * NULL (the default the initialiser sets) leaves the
     * deployment exactly as it was before this surface
     * existed: no variable is read or written. */
    const struct tinyc_deploy_boot_options *boot;
};

void tinyc_deploy_partition_options_defaults(
    struct tinyc_deploy_partition_options *o);

/* Deploy the unit into one partition of the disk the
 * callbacks describe.  Every write lands inside the named
 * partition, checked against its bounds - a write that
 * would leave the partition is refused, never clipped.
 * The partition table is never written, with one named
 * exception: under BIOS + OVERWRITE the deployment sets
 * the target partition's active flag (and clears the
 * others) - that flag byte is the boot pointer the policy
 * asks to move, and nothing else in the table moves.
 *
 *   UEFI: the partition is the EFI system partition.
 *     OVERWRITE installs the stub at EFI/BOOT/BOOTX64.EFI
 *     (the fallback name for the architecture the stub was
 *     built for; the stub recovers its own directory from
 *     its loaded-image path), COEXIST under EFI/TINYC.
 *     payload.bin, svcimg.bin (when present) and
 *     peerplan.bin (when present) sit beside the stub,
 *     where the stub looks for them.
 *   BIOS: the partition is a FAT partition with enough
 *     reserved sectors.  The stub blob's stage 1 replaces
 *     the boot code area of the partition's boot sector
 *     (its BPB is preserved byte for byte), stage 2 goes
 *     to partition sector 8 and the payload to partition
 *     sector 24, and the payload and service image are
 *     also written as files in the root directory. */
int tinyc_deploy_partition(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_partition_options *o,
    char *err, size_t errcap);

/* ---- disk image construction (low level) ---- */

/* one seed file for the image's data partition: its name
 * in the partition's root directory (8.3), the unix time
 * its directory entry carries, and whether it is a
 * directory (a directory seed has no bytes).  Its bytes
 * come through source TINYC_DEPLOY_SRC_SEED0 + i. */
struct tinyc_deploy_seed {
    const char *name;
    uint32_t mtime_unix;
    int is_dir;
};

struct tinyc_deploy_image_options {
    int arch;             /* TINYC_DEPLOY_AARCH64 or _X86_64 */
    uint64_t esp_bytes;   /* EFI system partition size; 0 = default */
    uint64_t data_bytes;  /* data partition size; 0 = default */
    const struct tinyc_deploy_seed *seeds;
    size_t seed_count;
};

void tinyc_deploy_image_options_defaults(
    struct tinyc_deploy_image_options *o);

/* The capacity in bytes an image target must offer for
 * these options and the caller's sources.  Pure layout
 * computation (the source sizes come through the source
 * callbacks); the caller prepares a fresh, zeroed target
 * of at least this capacity before building. */
int tinyc_deploy_image_size(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_image_options *o,
    uint64_t *bytes_out, char *err, size_t errcap);

/* Construct a bootable disk image in the target: a GPT
 * partition table, an EFI system partition holding the
 * stub at the architecture's fallback path
 * (\EFI\BOOT\BOOTAA64.EFI or \EFI\BOOT\BOOTX64.EFI - an
 * imported cloud image has no registered NVRAM boot
 * entry, so the fallback path is how the firmware finds
 * the stub), with payload.bin, svcimg.bin (when present)
 * and peerplan.bin (when present) beside it, and a data
 * partition holding the seed files.  The target must be
 * fresh and zeroed with at least the capacity
 * tinyc_deploy_image_size() reports; regions the layout
 * does not place content in are the caller's zeros, which
 * is what makes the result a function of the inputs only.
 * GUIDs in the table are fixed derivations from fixed
 * labels, the same on every host and every run. */
int tinyc_deploy_build_image(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_image_options *o,
    char *err, size_t errcap);

/* ---- boot entries (UEFI variables, BIOS flags) ----
 *
 * A deployed unit boots because something points the
 * firmware at it: on the disks the partition deployment
 * writes to, that pointer is either the architecture's
 * fallback file (what the earlier sections rely on) or a
 * registered firmware boot entry.  This section is the
 * library's surface for the registered kind: querying a
 * disk's boot entries, and settling them as part of a
 * deployment - which existing entries are kept, which
 * are dropped (backed up first, or deleted), whether the
 * deployed unit stands alone or coexists, and the order
 * and default of the result.
 *
 * The library still makes no OS calls and touches no
 * firmware itself.  Firmware variables (the Boot####
 * entries, BootOrder, BootNext and their kin, all in the
 * EFI global variable namespace, GUID
 * 8BE4DF61-93CA-11D2-AA0D-00E098032B8C) are reached only
 * through the caller's variable callbacks below: the
 * caller implements them with their own environment's
 * means (a running system's variable services, an
 * offline variable store, a guest agent - the library
 * neither knows nor cares), while every byte format -
 * the EFI_LOAD_OPTION a Boot#### variable holds, the
 * device paths inside it, the BootOrder array - is
 * parsed and assembled here.  GUIDs cross the callbacks
 * as 16 bytes in UEFI wire order (the first three fields
 * little-endian); variable names cross as NUL-terminated
 * ASCII, which covers the whole boot namespace.
 *
 * Scope, stated once: an entry belongs to a disk when
 * the media device path inside it names that disk's
 * partition - an HD node whose signature is the
 * partition's unique GUID (GPT) or the disk signature
 * plus partition number (MBR).  The caller supplies that
 * identity (struct tinyc_deploy_disk_id); the library
 * checks it against the disk's own bytes and refuses a
 * mismatch, but never guesses an identity itself.
 * Entries that belong to other disks, carry no HD node,
 * or do not parse are not the deployment's to manage:
 * they are never deleted or backed up, and in BootOrder
 * they keep their relative order behind the managed
 * block.  BootOrder slots whose variable no longer
 * exists are dropped (the firmware skips them anyway).
 * BootNext is a one-shot override owned by whoever set
 * it: this surface never reads, writes or reports it.
 *
 * BIOS has no variable store and no entry list: its
 * only boot pointer is the MBR active flag.  Under BIOS
 * the query below returns the partition-table view (one
 * entry per present partition, the flagged one marked
 * default), and the boot options accept exactly one
 * meaningful field, default_partition; every variable-
 * shaped parameter is refused by name, because there is
 * nothing it could act on.  Nothing in this section
 * pretends the two firmwares share a shape they do not.
 */

/* the firmware variable callbacks: the caller's channel
 * to the machine's variable store.  Every callback
 * returns 0 on success; var_get and var_next also use 1
 * for the ordinary negative (no such variable, no more
 * names); any other nonzero value is a failure and the
 * library reports it as an IO error.
 *
 *   var_get: read one variable.  Two-phase: with buf
 *     NULL the call only reports - *size_inout receives
 *     the variable's size in bytes and attrs_out (when
 *     non-NULL) its attributes.  With buf non-NULL,
 *     *size_inout carries the buffer capacity in and
 *     the copied size out.
 *   var_set: write one variable's full bytes and
 *     attributes, creating or replacing it.
 *   var_delete: delete one variable.
 *   var_next: enumerate the names under one GUID, one
 *     forward pass: name carries the previous name in
 *     (the empty string starts) and the next name out.
 *     The cursor lives in the caller's context; the
 *     library walks it strictly in order, once per
 *     operation.
 *   backup_write / backup_read: the byte channel for
 *     entry backups (see tinyc_deploy_boot_options).
 *     backup_write stores one blob under the name the
 *     library passes; backup_read is its two-phase
 *     mirror for tinyc_deploy_boot_restore().  Each is
 *     required only when an operation actually backs up
 *     or restores; an operation that needs one and
 *     finds it missing fails by name before changing
 *     anything. */
struct tinyc_deploy_vars {
    void *ctx;
    int (*var_get)(void *ctx, const uint8_t guid[16],
                   const char *name, uint32_t *attrs_out,
                   void *buf, size_t *size_inout);
    int (*var_set)(void *ctx, const uint8_t guid[16],
                   const char *name, uint32_t attrs,
                   const void *buf, size_t size);
    int (*var_delete)(void *ctx, const uint8_t guid[16],
                      const char *name);
    int (*var_next)(void *ctx, const uint8_t guid[16],
                    char *name, size_t namecap);
    int (*backup_write)(void *ctx, const char *name,
                        const void *buf, size_t size);
    int (*backup_read)(void *ctx, const char *name,
                       void *buf, size_t *size_inout);
};

/* a disk's identity, supplied by the caller: for a GPT
 * disk, the unique GUID of the partition the boot files
 * live on; for an MBR disk, the disk signature (the
 * 32-bit value at offset 440 of sector 0) and the
 * partition's number. */
#define TINYC_DEPLOY_DISK_GPT 1
#define TINYC_DEPLOY_DISK_MBR 2

struct tinyc_deploy_disk_id {
    int kind;               /* _DISK_GPT or _DISK_MBR */
    uint8_t part_guid[16];  /* GPT: partition GUID */
    uint32_t disk_signature;/* MBR: disk signature */
    int partition;          /* MBR: partition 1..4 */
};

/* one boot entry, as the query reports it */
#define TINYC_DEPLOY_ENTRY_REGISTERED 1 /* a Boot#### */
#define TINYC_DEPLOY_ENTRY_FILE       2 /* on the ESP,
                                           unregistered */
#define TINYC_DEPLOY_ENTRY_BIOS_PART  3 /* BIOS: one MBR
                                           partition */

#define TINYC_DEPLOY_BOOT_LABEL_MAX 96
#define TINYC_DEPLOY_BOOT_PATH_MAX  160

struct tinyc_deploy_boot_entry {
    int kind;         /* one of the ENTRY_ values */
    uint32_t boot_num;/* REGISTERED: the #### number;
                         otherwise 0xFFFFFFFF */
    /* the entry's description, as text: a registered
     * entry's UCS-2 description with non-ASCII
     * characters reported as '?'; empty for FILE (a
     * file has no label) and BIOS_PART entries */
    char label[TINYC_DEPLOY_BOOT_LABEL_MAX];
    int active;       /* REGISTERED: the load option's
                         ACTIVE flag, as stored; 0 for
                         the other kinds */
    /* the loader file's path on its partition, in
     * backslash form (\EFI\UBUNTU\GRUBX64.EFI);
     * empty for BIOS_PART entries */
    char path[TINYC_DEPLOY_BOOT_PATH_MAX];
    int partition;    /* the partition the entry sits
                         on: an MBR partition number or
                         a GPT partition index (1-based),
                         as its HD node states (for FILE
                         entries, the partition walked) */
    int order_pos;    /* 0-based position in BootOrder,
                         or -1 when not ordered (always
                         for FILE entries; under BIOS,
                         0 for the flagged partition
                         and -1 for the rest) */
    int is_default;   /* order_pos == 0 */
};

struct tinyc_deploy_boot_query_options {
    int firmware;   /* TINYC_DEPLOY_UEFI or _BIOS */
    struct tinyc_deploy_disk_id disk;
};

void tinyc_deploy_boot_query_options_defaults(
    struct tinyc_deploy_boot_query_options *o);

/* List the named disk's boot entries into the caller's
 * array: the registered entries that belong to the disk
 * (in BootOrder order, unordered ones after, by number),
 * then the bootable files on its ESP that no registered
 * entry on the disk points at (any .EFI file under
 * \EFI, by path).  *count_out always receives the total
 * found; pass entries NULL to count first.  A buffer
 * that cannot hold the total is an error (the count is
 * still reported), never a silently shortened list.
 * Under UEFI the variable callbacks are required: the
 * registered half of the list lives in the store, and
 * the query refuses to hand back half a list.  Under
 * BIOS the variable callbacks are neither required nor
 * used, and the result is the partition-table view
 * described in the section head.  The disk is read
 * through io's target_read; io's other callbacks are
 * not used. */
int tinyc_deploy_boot_query(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_vars *vars,
    const struct tinyc_deploy_boot_query_options *o,
    struct tinyc_deploy_boot_entry *entries, size_t cap,
    size_t *count_out, char *err, size_t errcap);

/* a reference to one entry, in the keep / order /
 * default parameters below: by Boot#### number, by
 * loader file path (matched case-insensitively against
 * the disk's entries and files, with or without the
 * leading backslash), or the deployed unit itself. */
#define TINYC_DEPLOY_REF_BOOTNUM 1
#define TINYC_DEPLOY_REF_PATH    2
#define TINYC_DEPLOY_REF_UNIT    3

struct tinyc_deploy_boot_ref {
    int kind;          /* one of the REF_ values */
    uint32_t boot_num; /* REF_BOOTNUM */
    const char *path;  /* REF_PATH */
};

/* how the entries the parameters drop are disposed of:
 * BACKUP hands the caller a complete backup of each
 * (through backup_write) before anything is deleted;
 * DELETE just deletes. */
#define TINYC_DEPLOY_BOOT_BACKUP 1
#define TINYC_DEPLOY_BOOT_DELETE 2

/* whether the deployed unit stands as the disk's only
 * entry, or coexists with the kept ones */
#define TINYC_DEPLOY_BOOT_MULTI  1
#define TINYC_DEPLOY_BOOT_SINGLE 2

struct tinyc_deploy_boot_options {
    /* the variable callbacks; required under UEFI,
     * unused under BIOS */
    const struct tinyc_deploy_vars *vars;
    /* the disk being deployed to */
    struct tinyc_deploy_disk_id disk;
    /* where this deployment placed the unit's files:
     * TINYC_DEPLOY_COEXIST (EFI\TINYC) or
     * TINYC_DEPLOY_OVERWRITE (EFI\BOOT).  When the
     * options ride on tinyc_deploy_partition (its boot
     * field), this must equal that call's policy. */
    int unit_policy;
    int mode;         /* BOOT_MULTI or BOOT_SINGLE */
    int disposition;  /* BOOT_BACKUP or BOOT_DELETE */
    /* the existing entries to keep, as refs.  MULTI
     * only: NULL keeps every entry on the disk; a
     * non-NULL set keeps exactly the named ones (a
     * REF_PATH naming an unregistered file registers
     * it).  The unit's own entry is always part of the
     * result and is never named here.  In SINGLE mode
     * the set must be empty. */
    const struct tinyc_deploy_boot_ref *keep;
    size_t keep_count;
    /* the full order of the result, as refs: its set
     * must be exactly the entries that will exist on
     * the disk afterwards (kept, newly registered, the
     * unit), each once - a set that does not match is
     * refused by name, never repaired silently.  NULL
     * composes the order: the default first, then the
     * unit when it is newly registered, the rest in
     * their previous BootOrder relative order (entries
     * that had no position go last among them, by
     * number), newly registered files last in keep
     * order. */
    const struct tinyc_deploy_boot_ref *order;
    size_t order_count;
    /* the default entry, as a ref; NULL means the unit
     * (when order is NULL) or the order's first entry.
     * The default is written as the head of BootOrder -
     * that is what "default" is in the variable - so
     * when order is given, the default must be its
     * first entry, and the two disagreeing is refused
     * by name. */
    const struct tinyc_deploy_boot_ref *default_entry;
    /* the unit entry's description; NULL is "Tinyc".
     * ASCII only. */
    const char *unit_label;
    /* BIOS only: after the deployment, flag this
     * partition active (and clear the others), under
     * either policy.  0 leaves the flags as the policy
     * alone dictates, which is today's behaviour. */
    int default_partition;
};

void tinyc_deploy_boot_options_defaults(
    struct tinyc_deploy_boot_options *o);

/* Settle the named disk's boot entries for a unit whose
 * files are already deployed (tinyc_deploy_partition
 * with its boot field does exactly this after placing
 * the files; this entry point is the same operation on
 * its own).  All parameter validation completes before
 * anything is written; the writes then go in the order
 * backups, new entries, deletions, BootOrder - chosen
 * so a failure partway leaves the machine bootable,
 * though variable stores are not transactional and the
 * failure is reported for the caller to settle.
 *
 * A backup blob is self-describing and complete: a
 * header (magic "TYCBK01", the entry's number, its
 * attributes, its position in BootOrder) followed by
 * the entry's complete variable bytes - everything
 * tinyc_deploy_boot_restore() needs to put the entry
 * back exactly.  Backups are written under the name
 * BOOT#### (the entry's number, uppercase hex).
 *
 * An existing entry whose path is the unit's own path
 * is the unit's slot: a redeployment reuses its number
 * and rewrites it whole.  New entries (the unit, files
 * the keep set registers) take the lowest Boot numbers
 * not used by any entry in the store. */
int tinyc_deploy_boot_apply(
    struct tinyc_deploy_io *io,
    const struct tinyc_deploy_boot_options *o,
    char *err, size_t errcap);

/* Put one backed-up entry back: read the blob named
 * through the vars' backup_read, check it, write the
 * variable again under its recorded number and
 * attributes, and reinsert the number into BootOrder
 * at its recorded position (or at the end when the
 * current order is shorter - the recorded position is
 * a position in the order the backup was taken from).
 * The number being occupied, or already present in
 * BootOrder, is refused by name before anything is
 * written.  Whether the entry's file still exists on
 * some disk is the caller's to check; this restores
 * the registration, whole.  *boot_num_out (when
 * non-NULL) receives the restored number. */
int tinyc_deploy_boot_restore(
    const struct tinyc_deploy_vars *vars,
    const char *backup_name, uint32_t *boot_num_out,
    char *err, size_t errcap);

/* ---- convenience layer (built only on the above) ---- */

/* One call: deploy the unit into partition `partition`
 * of the callbacks' disk, with the given firmware and
 * policy. */
int tinyc_deploy_partition_simple(
    struct tinyc_deploy_io *io, int firmware, int policy,
    int partition, char *err, size_t errcap);

/* One call: build the default disk image for `arch` in
 * the callbacks' target (no seed files). */
int tinyc_deploy_image_simple(
    struct tinyc_deploy_io *io, int arch,
    char *err, size_t errcap);

#ifdef __cplusplus
}
#endif

#endif /* TINYCDEPLOY_H */
