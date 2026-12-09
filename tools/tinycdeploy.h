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

struct tinyc_deploy_partition_options {
    int firmware;   /* TINYC_DEPLOY_UEFI or TINYC_DEPLOY_BIOS */
    int policy;     /* TINYC_DEPLOY_COEXIST or _OVERWRITE */
    int partition;  /* MBR partition number, 1..4 */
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
