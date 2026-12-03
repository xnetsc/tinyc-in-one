/* tinyc_url.h - network URL support for the compiler's add surfaces.
 *
 * The add surfaces of libtcc (tcc_add_include_path,
 * tcc_add_sysinclude_path, tcc_add_library_path, tcc_add_file,
 * tcc_add_library and, through them, the -I/-L/-l command-line
 * options) accept http:// and https:// URLs anywhere a path or a
 * file is accepted:
 *
 *   - a URL in a path list names a remote directory; header and
 *     library lookups resolve names underneath it;
 *   - a URL as a file names one remote file;
 *   - a fetched resource is either a single file or a zip package,
 *     decided by its content bytes (the PK\003\004 signature),
 *     never by the name it was fetched under. A zip package is
 *     unpacked and its contents take part by form: sources compile,
 *     headers resolve through the package directory, archives and
 *     shared objects link, and a package whose payload is a
 *     program (an ELF or PE executable plus the shared libraries
 *     it needs) runs as that program.
 *
 * Compilation itself never waits on the network: every fetch
 * happens at an add-surface call, ahead of the compile or link the
 * call leads to. Include directories are populated by closure -
 * the sources being compiled are scanned for the headers they
 * name, those headers are fetched and scanned in turn, and only
 * then does the preprocessor run, over local files alone.
 *
 * Fetched bytes live in a cache directory (see
 * tinyc_url_cache_root) keyed by the URL, so a resource is
 * downloaded once and reused by later compilations. This unit is
 * the only place that knows about HTTP: it fetches with the
 * project's own libcurl (statically linked, mbedTLS as its TLS
 * backend). The compiler's file logic proper - the preprocessor's
 * search, the linker's search - only ever sees local paths.
 */
#ifndef TINYC_URL_H
#define TINYC_URL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct TinycUrlCtx TinycUrlCtx;

/* Per-state bookkeeping (registered URL directories, their local
 * mirrors, fetch-attempt records, a staged binary package). One
 * context per TCCState, created lazily and freed with the state. */
TinycUrlCtx *tinyc_url_ctx_new(void);
void tinyc_url_ctx_free(TinycUrlCtx *ctx);

/* True when s names a network resource: an http:// or https://
 * URL. Anything else is a local path, byte for byte. */
int tinyc_url_is_url(const char *s);

/* The cache directory all fetched content lives under. Resolution
 * order: $TINYC_URL_CACHE, $XDG_CACHE_HOME/tinyc/url,
 * $HOME/.cache/tinyc/url, $TMPDIR/tinyc-url-cache. Created on
 * first use. */
const char *tinyc_url_cache_root(void);

/* Register a URL directory on the context (kind: 0 = include,
 * 1 = library). Returns the directory's local mirror directory -
 * a directory inside the cache, created empty, that fetched names
 * land in - or NULL when the mirror cannot be created. Registering
 * the same URL twice returns the same mirror. */
const char *tinyc_url_ctx_add_dir(TinycUrlCtx *ctx, const char *url, int kind);

/* The URL a local directory mirrors (a directory registered with
 * tinyc_url_ctx_add_dir, or a fetched file's directory registered
 * with tinyc_url_ctx_add_origin), or NULL when the directory is
 * not network-backed. */
const char *tinyc_url_ctx_dir_url(TinycUrlCtx *ctx, const char *local_dir);

/* Iterate the registered URL directories of one kind, in
 * registration order: index 0..count-1, *url and *mirror set per
 * index. */
int tinyc_url_ctx_dir_count(TinycUrlCtx *ctx, int kind);
void tinyc_url_ctx_dir_at(TinycUrlCtx *ctx, int kind, int index,
                          const char **url, const char **mirror);

/* Record a directory as the local landing spot of a fetched
 * file's URL parent: quoted #include lookups from files in
 * local_dir may fetch missing names from base_url into local_dir.
 * Mirror directories are origins for their own URL from the start. */
void tinyc_url_ctx_add_origin(TinycUrlCtx *ctx, const char *local_dir,
                              const char *base_url);
const char *tinyc_url_ctx_origin(TinycUrlCtx *ctx, const char *local_dir);

/* Fetch-attempt records, so a name that one directory did not have
 * is not requested from it again for every including file. A key
 * names one landing spot and one URL ("<slot> <url>"): an attempt
 * suppresses only the same fetch into the same directory, never a
 * fetch of the same URL into a different one. Noted keys persist
 * in the cache (attempted.log, one day per entry), so later
 * processes skip the same probes. */
int tinyc_url_ctx_attempted(TinycUrlCtx *ctx, const char *key);
void tinyc_url_ctx_note_attempt(TinycUrlCtx *ctx, const char *key);

/* Stage a binary package's program for tcc_run: exec_path is the
 * extracted executable, pkg_dir its package directory (the
 * directory the program's shared-library needs resolve against).
 * tinyc_url_ctx_staged_exec returns the staged path, or NULL. */
void tinyc_url_ctx_stage_exec(TinycUrlCtx *ctx, const char *exec_path,
                              const char *pkg_dir);
const char *tinyc_url_ctx_staged_exec(TinycUrlCtx *ctx, const char **pkg_dir);

/* Run a staged binary package as a child process: the program is
 * exec'd with argv (argv[0] replaced by the program path) and with
 * its package directory first on the library search path
 * (LD_LIBRARY_PATH on ELF hosts, the DLL search path on Windows),
 * so its DT_NEEDED / imported libraries resolve inside the
 * package. Returns the program's exit status, or 128 + signal
 * when it died on one, or -1 when it could not be started. */
int tinyc_url_run_staged(TinycUrlCtx *ctx, int argc, char **argv);

/* ---- fetching ---------------------------------------------------- */

/* Outcome of one fetch: TINYC_URL_OK (the resource is at dest),
 * TINYC_URL_NOT_FOUND (the server answered 404: the name is not
 * there), TINYC_URL_ERROR (anything else; tinyc_url_last_error
 * says what). */
#define TINYC_URL_OK 0
#define TINYC_URL_NOT_FOUND 1
#define TINYC_URL_ERROR -1

const char *tinyc_url_last_error(void);

/* Fetch url into the cache and return its local path (context
 * owned), or NULL on failure (tinyc_url_last_error set). A URL
 * already in the cache is returned without any network traffic. */
const char *tinyc_url_fetch_file(TinycUrlCtx *ctx, const char *url);

/* Fetch url to exactly dest (parent directories are created),
 * through a temporary file renamed into place, so a failed fetch
 * never leaves a partial file at dest. */
int tinyc_url_fetch_to(const char *url, const char *dest);

/* Join a directory URL and a name below it: dir + "/" + name with
 * exactly one slash between. Returns a malloc'd string, released
 * with tinyc_url_free. */
char *tinyc_url_join(const char *dir_url, const char *name);

/* Release a string this unit allocated (tinyc_url_join,
 * tinyc_url_hash_str, tinyc_url_hash_file). */
void tinyc_url_free(void *p);

/* ---- zip packages -------------------------------------------------- */

/* True when the file at path starts with the zip local-header
 * signature PK\003\004. Unreadable files are not zips. */
int tinyc_url_is_zip_file(const char *path);

/* Unpack the zip at zip_path into dest_dir (created as needed).
 * On success *names_out receives the entry names in package
 * (central directory) order - directories excluded - and the
 * return value is their count; free the list with
 * tinyc_url_free_names. Returns -1 on failure
 * (tinyc_url_last_error set). Entry names that are absolute or
 * climb out of dest_dir fail the whole unpack. */
int tinyc_url_unzip(const char *zip_path, const char *dest_dir,
                    char ***names_out);
void tinyc_url_free_names(char **names, int count);

/* Entry-list files: a package directory records its entries one
 * per line; these read and write that record. The list a read
 * returns is released with tinyc_url_free_names. */
int tinyc_url_read_name_list(const char *path, char ***names_out);
int tinyc_url_write_name_list(const char *path, char **names, int count);

/* True when the file at path is a runnable program: an ELF object
 * carrying a PT_INTERP segment and no DT_SONAME, or a PE image
 * without the DLL characteristic. Shared libraries and
 * relocatables are not programs. */
int tinyc_url_file_is_exec(const char *path);

/* Hex SHA-256 of a string, as a malloc'd 65-byte buffer. The
 * cache keys directory and file names on it. */
char *tinyc_url_hash_str(const char *s);
/* Hex SHA-256 of a file's content, malloc'd; NULL when the file
 * cannot be read. */
char *tinyc_url_hash_file(const char *path);

#ifdef __cplusplus
}
#endif
#endif /* TINYC_URL_H */
