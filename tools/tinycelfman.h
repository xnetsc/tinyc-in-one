/* tinycelfman.h - the ELF dependency-closure manifest
 * surface: a C function interface, called from the user's
 * own C program.  It has the same shape as the deployment
 * surface (tinycdeploy.h): not a standalone tool, but a
 * library the caller's program links and calls.
 *
 * Starting from one or more root ELF files, the library
 * walks the static load closure the way the dynamic
 * linker would - the PT_INTERP interpreter, then every
 * DT_NEEDED, recursively - and produces the verification
 * manifest fragment for that closure: one "file" line per
 * distinct file, in exactly the measured-boot manifest
 * format of the round-159 checker (sev-boot/checker.c)
 * and generator (tools/sevramfs.c):
 *
 *     file <sha384hex> <path>
 *
 * with the hash in lowercase hex (96 characters), the
 * path in target space (the path as it will appear in the
 * root filesystem being verified), and the lines sorted
 * by path byte-wise - the checker's own generator's
 * convention, so a fragment from this surface drops into
 * a manifest unchanged, beside the root/agent/module
 * lines the caller's own flow supplies.
 *
 * The library contains no OS calls at all: it opens no
 * file, reads no disk, lists no directory.  ELF parsing,
 * the dependency search and the hashing are pure byte
 * computation.  Every byte the library sees arrives
 * through the caller's callbacks (struct tinyc_elfman_io):
 * the caller implements "read this target-space path"
 * with their own OS's means, against whatever staging
 * area the root filesystem lives in, and the library
 * neither knows nor cares where that is.  Target-space
 * paths are what the callbacks receive and what the
 * manifest lines carry; mapping them to real storage is
 * sealed on the caller's side.
 *
 * This header is the whole interface, and it is one text
 * on every host and for every target: function
 * prototypes, option structures, enumerations and
 * semantics are identical everywhere, with no platform
 * variation of any kind.  The implementation is likewise
 * one portable C text - it parses ELF32 and ELF64, little
 * and big endian, because the target's architecture is a
 * property of the bytes, never of the host.
 *
 * Two layers, as everywhere in this project:
 *
 *   low level - the operations themselves:
 *     tinyc_elfman_inspect() parses one ELF object (its
 *     interpreter, DT_NEEDED names, DT_RPATH, DT_RUNPATH)
 *     without loading anything; tinyc_elfman_add_root()
 *     loads one root and its whole closure into the
 *     registry; tinyc_elfman_resolve() re-runs the search
 *     for one dependency of one loaded object, so a caller
 *     can ask where a name would land; the entry accessors
 *     expose the resulting set, and tinyc_elfman_emit()
 *     writes it out as manifest lines through the emit
 *     callback.  Options carry defaults (the *_defaults()
 *     initialiser) and every field may be overridden.
 *
 *   convenience - tinyc_elfman_manifest(): one call -
 *     reset, add every root, emit the fragment.
 *
 * The search, stated in full (this is the dynamic
 * linker's standard rule set, and it is part of the
 * contract):
 *
 *   - A DT_NEEDED name containing '/' is used as-is (after
 *     token expansion); no search happens.  A relative
 *     such name is taken from the target space's root:
 *     target space has no working directory for it to be
 *     relative to, and the checker's paths are
 *     root-relative.
 *   - Otherwise the directories below are tried in order,
 *     and the first candidate that exists wins:
 *       1. the DT_RPATH directories of the object that
 *          needs the dependency, then of the object that
 *          caused it to be loaded, and so on up the load
 *          chain to the root - but only when the needing
 *          object has no DT_RUNPATH (the old-style RPATH
 *          rule; an ancestor's DT_RUNPATH never applies);
 *       2. the caller's library path (the options'
 *          lib_paths - the LD_LIBRARY_PATH analogue);
 *       3. the DT_RUNPATH directories of the needing
 *          object alone (RUNPATH reaches direct
 *          dependencies only);
 *       4. the default system paths (the options'
 *          default_paths; built-in default "/lib",
 *          "/usr/lib").
 *     The linker's cache (/etc/ld.so.cache) is not
 *     consulted: the default directories are searched
 *     directly, which yields the same set.
 *   - Token expansion in RPATH/RUNPATH/NEEDED strings
 *     follows the standard: $ORIGIN (or ${ORIGIN}) is the
 *     directory containing the object the string belongs
 *     to; $LIB and $PLATFORM expand to the options'
 *     lib_token / platform_token.  Any other $ sequence
 *     is left as-is.  Empty elements in a colon list are
 *     ignored (target space has no "current directory").
 *   - Existence is tested through the callbacks: a
 *     candidate exists when file_size answers for it, or
 *     file_link reports it is a symbolic link.
 *   - The interpreter named by PT_INTERP is part of the
 *     closure: it gets an entry, and its own DT_NEEDED
 *     entries are resolved with the interpreter in the
 *     load chain of the object that named it.
 *   - A dependency that resolves to a symbolic link
 *     produces two entries: the link path itself (hashed
 *     the checker's way, over the link target string) and
 *     the link's target file (hashed over its bytes, and
 *     parsed for the recursion).  Relative link targets
 *     resolve against the link's directory; paths are
 *     normalised lexically ("." and ".." collapse).
 *   - Entries are deduplicated by resolved target-space
 *     path: the same file reached from many places
 *     produces exactly one line.
 *
 * Named boundaries (part of the contract, not fine
 * print): this surface covers only the statically
 * reachable load closure.  Libraries a program opens at
 * run time with dlopen cannot be seen in any ELF file
 * and are NOT in the closure; configuration files and
 * plugin directories are likewise outside the ELF
 * dependency definition.  The caller lists those in the
 * manifest through the round-159 manifest's own
 * mechanisms (as sevramfs gen lists a whole tree).
 * Caller-supplied paths are taken as given; restrictions
 * a loader applies at run time (for example in
 * secure-execution mode) are a property of that
 * invocation, not of the closure definition implemented
 * here.  A root or dependency that is not an ELF file is
 * refused with TINYC_ELFMAN_E_FORMAT, not silently
 * skipped.
 *
 * Errors: every function returns TINYC_ELFMAN_OK (0) or a
 * negative TINYC_ELFMAN_E_* code, and when err is
 * non-NULL it also writes a description into the caller's
 * buffer.  An unfound dependency's description names the
 * needing object, every directory searched in order and
 * which rule each came from, and what to add to fix it;
 * errors speak only about the caller's inputs and this
 * contract, never about library internals.
 *
 * The implementation keeps its working state in one
 * internal registry: calls are one at a time (a program
 * that generates from several threads serialises the
 * calls itself).  This is a property of the surface,
 * stated here, not a platform difference.
 */
#ifndef TINYCELFMAN_H
#define TINYCELFMAN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- result codes ---- */
#define TINYC_ELFMAN_OK        0
#define TINYC_ELFMAN_E_ARG    (-1)  /* an argument or option is invalid */
#define TINYC_ELFMAN_E_IO     (-2)  /* a caller IO callback failed */
#define TINYC_ELFMAN_E_FORMAT (-3)  /* input bytes are not the ELF they claim to be */
#define TINYC_ELFMAN_E_NOTFOUND (-4) /* a dependency was found nowhere */
#define TINYC_ELFMAN_E_LIMIT  (-5)  /* a surface capacity was exceeded */
#define TINYC_ELFMAN_E_NOMEM  (-6)  /* an allocation failed */

/* ---- capacities (one set, every host) ---- */
#define TINYC_ELFMAN_PATH_MAX   1024  /* a target-space path */
#define TINYC_ELFMAN_NAME_MAX   256   /* one DT_NEEDED / token string */
#define TINYC_ELFMAN_MAX_NEEDED 128   /* DT_NEEDED entries per object */
#define TINYC_ELFMAN_MAX_ENTRIES 4096 /* closure entries (the checker's cap) */

/* ---- the caller's system-function callbacks ----
 *
 * The only IO channel the library has.  Every callback
 * returns 0 on success and nonzero on failure, and takes
 * the caller's own context pointer first.  All paths are
 * target-space paths; where they really live is sealed
 * on the caller's side.
 *
 *   file_size: the byte size of the file at path.  Also
 *     the existence test for search candidates.
 *   file_read: read exactly n bytes at byte offset off.
 *     A short read is a failure.
 *   file_link: symbolic-link query.  May be NULL, in
 *     which case every path is treated as a regular
 *     file.  When present: return 0 and the link target
 *     (NUL-terminated when it fits, its full length in
 *     len_out) if path is a symbolic link; return nonzero
 *     if it is not one.  A caller whose tree contains
 *     symlinked libraries must provide it - the checker
 *     hashes a link over its target string, and only this
 *     callback can say a path is a link.
 *   emit: receives the manifest fragment bytes, in
 *     order.  Required by tinyc_elfman_emit() and
 *     tinyc_elfman_manifest(); other calls never use it.
 *
 * The dependency search never enumerates a directory -
 * like the linker, it constructs candidate paths and
 * tests them - so no list callback exists.
 */
struct tinyc_elfman_io {
    void *ctx;
    int (*file_size)(void *ctx, const char *path,
                     uint64_t *bytes_out);
    int (*file_read)(void *ctx, const char *path,
                     uint64_t off, void *buf, size_t n);
    int (*file_link)(void *ctx, const char *path,
                     char *buf, size_t cap, size_t *len_out);
    int (*emit)(void *ctx, const char *text, size_t n);
};

/* ---- options ---- */

struct tinyc_elfman_options {
    /* the library path: tried after the RPATH chain and
     * before DT_RUNPATH (the LD_LIBRARY_PATH analogue).
     * NULL / 0: none. */
    const char *const *lib_paths;
    size_t lib_path_count;
    /* the default system paths, tried last.  NULL / 0:
     * the built-in defaults "/lib" and "/usr/lib". */
    const char *const *default_paths;
    size_t default_path_count;
    /* $LIB expansion (default "lib") and $PLATFORM
     * expansion (default ""). */
    const char *lib_token;
    const char *platform_token;
};

void tinyc_elfman_options_defaults(
    struct tinyc_elfman_options *o);

/* ---- one parsed ELF object (tinyc_elfman_inspect) ---- */

struct tinyc_elfman_object {
    int elf_class;      /* 32 or 64 */
    int little_endian;  /* 1 little, 0 big */
    int has_dynamic;    /* 0 for a statically linked object */
    char interp[TINYC_ELFMAN_PATH_MAX]; /* "" when no PT_INTERP */
    char rpath[TINYC_ELFMAN_PATH_MAX];  /* "" when no DT_RPATH */
    char runpath[TINYC_ELFMAN_PATH_MAX];/* "" when no DT_RUNPATH */
    size_t needed_count;
    char needed[TINYC_ELFMAN_MAX_NEEDED][TINYC_ELFMAN_NAME_MAX];
};

/* Parse the ELF object at path (bytes through the
 * callbacks) and fill out.  Loads nothing, registers
 * nothing. */
int tinyc_elfman_inspect(
    struct tinyc_elfman_io *io, const char *path,
    struct tinyc_elfman_object *out,
    char *err, size_t errcap);

/* ---- the registry (low level) ---- */

/* Forget every loaded object and entry. */
void tinyc_elfman_reset(void);

/* Load the root object at path and its whole closure:
 * the interpreter, every DT_NEEDED recursively, each
 * resolved by the search in the header contract, each
 * hashed and entered once.  Roots accumulate - call
 * add_root once per root (a single root is the common
 * case); the entry set is the union of all roots'
 * closures. */
int tinyc_elfman_add_root(
    struct tinyc_elfman_io *io,
    const struct tinyc_elfman_options *o,
    const char *path, char *err, size_t errcap);

/* Re-run the search for soname as a dependency of the
 * already-loaded object at requester_path, and write the
 * resolved target-space path to out.  Answers "where
 * would this name land" without loading it. */
int tinyc_elfman_resolve(
    struct tinyc_elfman_io *io,
    const struct tinyc_elfman_options *o,
    const char *requester_path, const char *soname,
    char *out, size_t outcap, char *err, size_t errcap);

/* One closure entry, in the sorted order emit() uses. */
struct tinyc_elfman_entry {
    char path[TINYC_ELFMAN_PATH_MAX];
    char hash_hex[97];  /* the SHA-384, lowercase hex */
    uint64_t size;      /* bytes hashed: file size, or the
                           link target's length for a link */
    int is_symlink;
};

size_t tinyc_elfman_entry_count(void);
int tinyc_elfman_entry_get(size_t i,
                           struct tinyc_elfman_entry *out);

/* Emit the entry set as manifest lines -
 * "file <sha384hex> <path>\n" per entry, sorted by path
 * byte-wise - through io->emit. */
int tinyc_elfman_emit(struct tinyc_elfman_io *io,
                      char *err, size_t errcap);

/* ---- convenience layer (built only on the above) ---- */

/* One call: reset, add every root in roots[0..nroots),
 * emit the fragment through io->emit.  A single root is
 * roots = { path }, nroots = 1. */
int tinyc_elfman_manifest(
    struct tinyc_elfman_io *io,
    const struct tinyc_elfman_options *o,
    const char *const *roots, size_t nroots,
    char *err, size_t errcap);

#ifdef __cplusplus
}
#endif

#endif /* TINYCELFMAN_H */
