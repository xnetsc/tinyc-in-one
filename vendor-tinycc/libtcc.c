/*
 *  TCC - Tiny C Compiler
 *
 *  Copyright (c) 2001-2004 Fabrice Bellard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#ifndef ONE_SOURCE
# define ONE_SOURCE 1
#endif

#if ONE_SOURCE
#include "tccpp.c"
#include "tccgen.c"
#include "tccdbg.c"
#include "tccasm.c"
#include "tccelf.c"
#include "tccrun.c"
#ifndef TINYC_FLAT_LIB
/* the hosted image loader (tccload.c) is a user-mode
 * loader for a host process: it maps and protects memory
 * in that process, forks for its subprocess mode and
 * resolves an image's dependencies through the host
 * dynamic loader. The flat environment has no host
 * process and no dynamic loader, so the flat library
 * build leaves it out; the support unit carries its
 * entry points as named failures. */
#include "tccload.c"
#endif
#ifdef TCC_TARGET_I386
#include "i386-gen.c"
#include "i386-link.c"
#include "i386-asm.c"
#elif defined(TCC_TARGET_ARM)
#include "arm-gen.c"
#include "arm-link.c"
#include "arm-asm.c"
#elif defined(TCC_TARGET_ARM64)
#include "arm64-gen.c"
#include "arm64-link.c"
#include "arm64-asm.c"
#elif defined(TCC_TARGET_C67)
#include "c67-gen.c"
#include "c67-link.c"
#include "tcccoff.c"
#elif defined(TCC_TARGET_X86_64)
#include "x86_64-gen.c"
#include "x86_64-link.c"
#include "i386-asm.c"
#elif defined(TCC_TARGET_RISCV64)
#include "riscv64-gen.c"
#include "riscv64-link.c"
#include "riscv64-asm.c"
#else
#error unknown target
#endif
#ifdef TCC_TARGET_PE
#include "tccpe.c"
#endif
#ifdef TCC_TARGET_MACHO
#include "tccmacho.c"
#endif
#endif /* ONE_SOURCE */

#include "tcc.h"

/* Error recovery with setjmp/longjmp.
   On Windows the C library longjmp() unwinds the stack through
   RtlUnwind, which restores each frame's saved XMM registers from
   the addresses in the function's unwind info. GCC emits the save
   offset for a function that keeps a frame pointer (tcc_compile
   must: setjmp takes the frame address) relative to the
   post-prologue stack pointer, while the unwinder adds it to the
   frame pointer. The two differ by the prologue size, so the
   unwinder reads past the frame; when the frame sits close to the
   top of the thread stack (a deep caller stack, e.g. a JS engine
   calling through FFI) the address is unmapped and the process
   faults inside RtlVirtualUnwind. GCC's builtin setjmp/longjmp
   restore the stack directly without unwinding, so use them for
   the error path on Windows. The guest setjmp/longjmp used by
   tcc_run() is unaffected: it lives in tccrun.c and keeps the C
   library pair. */
#if defined(_WIN32) && defined(__GNUC__)
#define TCC_ERROR_SETJMP(buf) __builtin_setjmp(buf)
#define TCC_ERROR_LONGJMP(buf, val) __builtin_longjmp(buf, val)
#else
#define TCC_ERROR_SETJMP(buf) setjmp(buf)
#define TCC_ERROR_LONGJMP(buf, val) longjmp(buf, val)
#endif

/********************************************************/
/* global variables */

/* XXX: get rid of this ASAP (or maybe not) */
ST_DATA struct TCCState *tcc_state;
TCC_SEM(static tcc_compile_sem);
/* an array of pointers to memory to be free'd after errors */
ST_DATA void** stk_data;
ST_DATA int nb_stk_data;
/* option -d<num> (for general development purposes) */
ST_DATA int g_debug;

/********************************************************/
#ifdef _WIN32
ST_FUNC char *normalize_slashes(char *path)
{
    char *p;
    for (p = path; *p; ++p)
        if (*p == '\\')
            *p = '/';
    return path;
}

#if defined LIBTCC_AS_DLL && !defined CONFIG_TCCDIR
static HMODULE tcc_module;
BOOL WINAPI DllMain (HINSTANCE hDll, DWORD dwReason, LPVOID lpReserved)
{
    if (DLL_PROCESS_ATTACH == dwReason)
        tcc_module = hDll;
    return TRUE;
}
#else
#define tcc_module NULL /* NULL means executable itself */
#endif

#ifndef CONFIG_TCCDIR
/* on win32, we suppose the lib and includes are at the location of 'tcc.exe' */
static inline char *config_tccdir_w32(char *path)
{
    char *p;
    GetModuleFileNameA(tcc_module, path, MAX_PATH);
    p = tcc_basename(normalize_slashes(strlwr(path)));
    if (p > path)
        --p;
    *p = 0;
    return path;
}
#define CONFIG_TCCDIR config_tccdir_w32(alloca(MAX_PATH))
#endif

#ifdef TCC_IS_NATIVE
static void tcc_add_systemdir(TCCState *s)
{
    char buf[1000];
    GetSystemDirectoryA(buf, sizeof buf);
    tcc_add_library_path(s, normalize_slashes(buf));
}
#endif
/* for tcc -E : On windows (depending on compiler) a FILE*
   must be created by the same module where it is used. */
PUB_FUNC FILE *tcc_fopen(const char *f, const char *m) {
    return fopen(f, m);
}
PUB_FUNC int tcc_fclose(FILE *f) {
    return fclose(f);
}
#endif
/********************************************************/

PUB_FUNC void tcc_enter_state(TCCState *s1)
{
    if (s1->error_set_jmp_enabled)
        return;
    WAIT_SEM(&tcc_compile_sem);
    tcc_state = s1;
}

PUB_FUNC void tcc_exit_state(TCCState *s1)
{
    if (s1->error_set_jmp_enabled)
        return;
    tcc_state = NULL;
    POST_SEM(&tcc_compile_sem);
}

/********************************************************/
/* copy a string and truncate it. */
ST_FUNC char *pstrcpy(char *buf, size_t buf_size, const char *s)
{
    char *q, *q_end;
    int c;

    if (buf_size > 0) {
        q = buf;
        q_end = buf + buf_size - 1;
        while (q < q_end) {
            c = *s++;
            if (c == '\0')
                break;
            *q++ = c;
        }
        *q = '\0';
    }
    return buf;
}

/* strcat and truncate. */
ST_FUNC char *pstrcat(char *buf, size_t buf_size, const char *s)
{
    size_t len;
    len = strlen(buf);
    if (len < buf_size)
        pstrcpy(buf + len, buf_size - len, s);
    return buf;
}

ST_FUNC char *pstrncpy(char *out, size_t buf_size, const char *s, size_t num)
{
    if (num >= buf_size)
        num = buf_size - 1;
    memcpy(out, s, num);
    out[num] = '\0';
    return out;
}

/* extract the basename of a file */
PUB_FUNC char *tcc_basename(const char *name)
{
    char *p = (char *)strchr(name, 0);
    while (p > name && !IS_DIRSEP(p[-1]))
        --p;
    return p;
}

/* extract extension part of a file
 *
 * (if no extension, return pointer to end-of-string)
 */
PUB_FUNC char *tcc_fileextension (const char *name)
{
    char *b = tcc_basename(name);
    char *e = strrchr(b, '.');
    return e ? e : strchr(b, 0);
}

ST_FUNC char *tcc_load_text(int fd)
{
    int len = lseek(fd, 0, SEEK_END);
    char *buf = load_data(fd, 0, len + 1);
    buf[len] = 0;
    return buf;
}

/* replace *pp by copy of 'str' or NULL */
static void tcc_set_str(char **pp, const char *str)
{
    tcc_free(*pp);
    *pp = str ? tcc_strdup(str) : NULL;
}

/* set/append 'str' to *pp (separated by 'sep' unless 0) */
static void tcc_concat_str(char **pp, const char *str, int sep)
{
    int l = *pp ? strlen(*pp) + !!sep : 0;
    *pp = tcc_realloc(*pp, l + strlen(str) + 1);
    if (l && sep) ((*pp)[l - 1] = sep);
    strcpy(*pp + l, str);
}

/********************************************************/
/* memory management */

/* we'll need the actual versions for a minute */
#undef free
#undef realloc

static void *default_reallocator(void *ptr, unsigned long size)
{
    void *ptr1;
    if (size == 0) {
        free(ptr);
        ptr1 = NULL;
    }
    else {
        ptr1 = realloc(ptr, size);
        if (!ptr1) {
            fprintf(stderr, "tcc: memory full\n");
            exit (1);
        }
    }
    return ptr1;
}

ST_FUNC void libc_free(void *ptr)
{
    free(ptr);
}

/* defined to be not used */
#define free(p) use_tcc_free(p)
#define realloc(p, s) use_tcc_realloc(p, s)

/* global so that every tcc_alloc()/tcc_free() call doesn't need to be changed */
static void *(*reallocator)(void*, unsigned long) = default_reallocator;

LIBTCCAPI void tcc_set_realloc(TCCReallocFunc *my_realloc)
{
    reallocator = my_realloc ? my_realloc : default_reallocator;
}

/* The service image provider (see libtcc.h): process-wide, set
   once by the embedding layer, NULL in the standalone compiler.
   tccelf.c's placement hook consults it through the helper
   below when no library path holds the image. */
static void *svc_image_provider_opaque;
static TCCSvcImageFunc *svc_image_provider_func;

LIBTCCAPI void tcc_set_svc_image_provider(void *opaque,
                                          TCCSvcImageFunc *func)
{
    svc_image_provider_opaque = opaque;
    svc_image_provider_func = func;
}

const char *tcc_svc_image_provide(const char *imgname)
{
    if (!svc_image_provider_func)
        return NULL;
    return svc_image_provider_func(svc_image_provider_opaque, imgname);
}

/* in case MEM_DEBUG is #defined */
#undef tcc_free
#undef tcc_malloc
#undef tcc_realloc
#undef tcc_mallocz
#undef tcc_strdup

PUB_FUNC void tcc_free(void *ptr)
{
    reallocator(ptr, 0);
}

PUB_FUNC void *tcc_malloc(unsigned long size)
{
    return reallocator(0, size);
}

PUB_FUNC void *tcc_realloc(void *ptr, unsigned long size)
{
    return reallocator(ptr, size);
}

PUB_FUNC void *tcc_mallocz(unsigned long size)
{
    void *ptr;
    ptr = tcc_malloc(size);
    if (size)
        memset(ptr, 0, size);
    return ptr;
}

PUB_FUNC char *tcc_strdup(const char *str)
{
    char *ptr;
    ptr = tcc_malloc(strlen(str) + 1);
    strcpy(ptr, str);
    return ptr;
}

#ifdef MEM_DEBUG

#define MEM_DEBUG_MAGIC1 0xFEEDDEB1
#define MEM_DEBUG_MAGIC2 0xFEEDDEB2
#define MEM_DEBUG_MAGIC3 0xFEEDDEB3
#define MEM_DEBUG_FILE_LEN 40
#define MEM_DEBUG_CHECK3(header) \
    (((unsigned char *) header->magic3) + header->size)
#define MEM_USER_PTR(header) \
    ((char *)header + offsetof(mem_debug_header_t, magic3))
#define MEM_HEADER_PTR(ptr) \
    (mem_debug_header_t *)((char*)ptr - offsetof(mem_debug_header_t, magic3))

struct mem_debug_header {
    unsigned magic1;
    unsigned size;
    struct mem_debug_header *prev;
    struct mem_debug_header *next;
    int line_num;
    char file_name[MEM_DEBUG_FILE_LEN];
    unsigned magic2;
    ALIGNED(16) unsigned char magic3[4];
};

typedef struct mem_debug_header mem_debug_header_t;

TCC_SEM(static mem_sem);
static mem_debug_header_t *mem_debug_chain;
static unsigned mem_cur_size;
static unsigned mem_max_size;
static int nb_states;

static mem_debug_header_t *malloc_check(void *ptr, const char *msg)
{
    mem_debug_header_t * header = MEM_HEADER_PTR(ptr);
    if (header->magic1 != MEM_DEBUG_MAGIC1 ||
        header->magic2 != MEM_DEBUG_MAGIC2 ||
        read32le(MEM_DEBUG_CHECK3(header)) != MEM_DEBUG_MAGIC3 ||
        header->size == (unsigned)-1) {
        fprintf(stderr, "%s check failed\n", msg);
        if (header->magic1 == MEM_DEBUG_MAGIC1)
            fprintf(stderr, "%s:%u: block allocated here.\n",
                header->file_name, header->line_num);
        exit(1);
    }
    return header;
}

PUB_FUNC void *tcc_malloc_debug(unsigned long size, const char *file, int line)
{
    int ofs;
    mem_debug_header_t *header;
    if (!size)
        return NULL;
    header = tcc_malloc(sizeof(mem_debug_header_t) + size);
    header->magic1 = MEM_DEBUG_MAGIC1;
    header->magic2 = MEM_DEBUG_MAGIC2;
    header->size = size;
    write32le(MEM_DEBUG_CHECK3(header), MEM_DEBUG_MAGIC3);
    header->line_num = line;
    ofs = strlen(file) + 1 - MEM_DEBUG_FILE_LEN;
    strcpy(header->file_name, file + (ofs > 0 ? ofs : 0));
    WAIT_SEM(&mem_sem);
    header->next = mem_debug_chain;
    header->prev = NULL;
    if (header->next)
        header->next->prev = header;
    mem_debug_chain = header;
    mem_cur_size += size;
    if (mem_cur_size > mem_max_size)
        mem_max_size = mem_cur_size;
    POST_SEM(&mem_sem);
    return MEM_USER_PTR(header);
}

PUB_FUNC void tcc_free_debug(void *ptr)
{
    mem_debug_header_t *header;
    if (!ptr)
        return;
    header = malloc_check(ptr, "tcc_free");
    WAIT_SEM(&mem_sem);
    mem_cur_size -= header->size;
    header->size = (unsigned)-1;
    if (header->next)
        header->next->prev = header->prev;
    if (header->prev)
        header->prev->next = header->next;
    if (header == mem_debug_chain)
        mem_debug_chain = header->next;
    POST_SEM(&mem_sem);
    tcc_free(header);
}

PUB_FUNC void *tcc_mallocz_debug(unsigned long size, const char *file, int line)
{
    void *ptr;
    ptr = tcc_malloc_debug(size,file,line);
    if (size)
        memset(ptr, 0, size);
    return ptr;
}

PUB_FUNC void *tcc_realloc_debug(void *ptr, unsigned long size, const char *file, int line)
{
    mem_debug_header_t *header;
    int mem_debug_chain_update = 0;

    if (!ptr)
        return tcc_malloc_debug(size, file, line);
    if (!size) {
        tcc_free_debug(ptr);
        return NULL;
    }
    header = malloc_check(ptr, "tcc_realloc");
    WAIT_SEM(&mem_sem);
    mem_cur_size -= header->size;
    mem_debug_chain_update = (header == mem_debug_chain);
    header = tcc_realloc(header, sizeof(mem_debug_header_t) + size);
    header->size = size;
    write32le(MEM_DEBUG_CHECK3(header), MEM_DEBUG_MAGIC3);
    if (header->next)
        header->next->prev = header;
    if (header->prev)
        header->prev->next = header;
    if (mem_debug_chain_update)
        mem_debug_chain = header;
    mem_cur_size += size;
    if (mem_cur_size > mem_max_size)
        mem_max_size = mem_cur_size;
    POST_SEM(&mem_sem);
    return MEM_USER_PTR(header);
}

PUB_FUNC char *tcc_strdup_debug(const char *str, const char *file, int line)
{
    char *ptr;
    ptr = tcc_malloc_debug(strlen(str) + 1, file, line);
    strcpy(ptr, str);
    return ptr;
}

PUB_FUNC void tcc_memcheck(int d)
{
    WAIT_SEM(&mem_sem);
    nb_states += d;
    if (0 == nb_states && mem_cur_size) {
        mem_debug_header_t *header = mem_debug_chain;
        fflush(stdout);
        fprintf(stderr, "MEM_DEBUG: mem_leak= %d bytes, mem_max_size= %d bytes\n",
            mem_cur_size, mem_max_size);
        while (header) {
            fprintf(stderr, "%s:%u: error: %u bytes leaked\n",
                header->file_name, header->line_num, header->size);
            header = header->next;
        }
        fflush(stderr);
        mem_cur_size = 0;
        mem_max_size = 0;
        mem_debug_chain = NULL;
#if MEM_DEBUG-0 == 2
        exit(2);
#endif
    }
    POST_SEM(&mem_sem);
}

/* restore the debug versions */
#define tcc_free(ptr)           tcc_free_debug(ptr)
#define tcc_malloc(size)        tcc_malloc_debug(size, __FILE__, __LINE__)
#define tcc_mallocz(size)       tcc_mallocz_debug(size, __FILE__, __LINE__)
#define tcc_realloc(ptr,size)   tcc_realloc_debug(ptr, size, __FILE__, __LINE__)
#define tcc_strdup(str)         tcc_strdup_debug(str, __FILE__, __LINE__)

#endif /* MEM_DEBUG */

#ifdef _WIN32
# define realpath(file, buf) _fullpath(buf, file, 260)
#endif

/* for #pragma once */
ST_FUNC int normalized_PATHCMP(const char *f1, const char *f2)
{
    char *p1, *p2;
    int ret = 1;
    if (!!(p1 = realpath(f1, NULL))) {
        if (!!(p2 = realpath(f2, NULL))) {
            ret = PATHCMP(p1, p2);
            libc_free(p2); /* realpath() requirement */
        }
        libc_free(p1);
    }
    return ret;
}

/********************************************************/
/* dynarrays */

ST_FUNC void dynarray_add(void *ptab, int *nb_ptr, void *data)
{
    int nb, nb_alloc;
    void **pp;

    nb = *nb_ptr;
    pp = *(void ***)ptab;
    /* every power of two we double array size */
    if ((nb & (nb - 1)) == 0) {
        if (!nb)
            nb_alloc = 1;
        else
            nb_alloc = nb * 2;
        pp = tcc_realloc(pp, nb_alloc * sizeof(void *));
        *(void***)ptab = pp;
    }
    pp[nb++] = data;
    *nb_ptr = nb;
}

ST_FUNC void dynarray_reset(void *pp, int *n)
{
    void **p;
    for (p = *(void***)pp; *n; ++p, --*n)
        if (*p)
            tcc_free(*p);
    tcc_free(*(void**)pp);
    *(void**)pp = NULL;
}

static void dynarray_split(char ***argv, int *argc, const char *p, int sep)
{
    int qot, c;
    CString str;
    for(;;) {
        while (c = (unsigned char)*p, c <= ' ' && c != '\0')
            ++p;
        if (c == '\0')
            break;
        cstr_new(&str);
        qot = 0;
        do {
            ++p;
            if (sep) { /* e.g. to split -Wl,-opt,arg */
                if (c == sep)
                    break;
            } else {
                /* e.g. for tcc_set_options() or "tcc @listfile" */
                if (c == '\\' && (*p == '"' || *p == '\\')) {
                    c = *p++;
                } else if (c == '"') {
                    qot ^= 1;
                    continue;
                } else if (c <= ' ' && !qot) {
                    break;
                }
            }
            cstr_ccat(&str, c);
        } while (c = (unsigned char)*p, c != '\0');
        cstr_ccat(&str, '\0');
        //printf("<%s>\n", str.data);
        dynarray_add(argv, argc, str.data);
    }
}

static void tcc_split_path(TCCState *s, void *p_ary, int *p_nb_ary, const char *in)
{
    const char *p;
    do {
        int c;
        CString str;

        cstr_new(&str);
        for (p = in; c = *p, c != '\0' && c != PATHSEP[0]; ++p) {
            if (c == '{' && p[1] && p[2] == '}') {
                c = p[1], p += 2;
                if (c == 'B')
                    cstr_cat(&str, s->tcc_lib_path, -1);
                if (c == 'R')
                    cstr_cat(&str, CONFIG_SYSROOT, -1);
                if (c == 'f' && file) {
                    /* substitute current file's dir */
                    const char *f = file->true_filename;
                    const char *b = tcc_basename(f);
                    if (b > f)
                        cstr_cat(&str, f, b - f - 1);
                    else
                        cstr_cat(&str, ".", 1);
                }
            } else {
                cstr_ccat(&str, c);
            }
        }
        if (str.size) {
            cstr_ccat(&str, '\0');
            dynarray_add(p_ary, p_nb_ary, str.data);
        }
        in = p+1;
    } while (*p);
}

#ifdef TINYC_HAVE_URL
/********************************************************/
/* tinyc: URL add surfaces (core/tcc_url.c)
 *
 * The add surfaces accept http:// and https:// URLs wherever a
 * path or a file is accepted. A URL in a path list registers a
 * remote directory; its local mirror inside the fetch cache takes
 * the directory's place in the path list, and header/library
 * names are fetched into the mirror before the compile or link
 * that needs them (include closure prefetch below, per-name fetch
 * in tcc_add_library_internal). A URL given as a file is fetched
 * to the cache and then treated exactly like the local file -
 * including the zip-package handling, which keys on the content
 * signature, not on the name. Nothing in the preprocessor or the
 * linker changes: by the time they run, every name resolves to a
 * local file. */

#include <sys/stat.h>

static TinycUrlCtx *url_ctx_of(TCCState *s)
{
    if (!s->url_ctx)
        s->url_ctx = tinyc_url_ctx_new();
    return (TinycUrlCtx *)s->url_ctx;
}

static int url_path_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static void url_dirname(const char *path, char *out, size_t out_size)
{
    const char *slash = strrchr(path, '/');
    size_t n = slash ? (size_t)(slash - path) : 0;
    if (n >= out_size) n = out_size - 1;
    memcpy(out, path, n);
    out[n] = 0;
    if (n == 0) {
        out[0] = '.';
        out[1] = 0;
    }
}

static int url_join_path(char *buf, size_t size, const char *dir,
                         const char *name)
{
    size_t dl = strlen(dir);
    int slash = dl == 0 || dir[dl - 1] != '/';
    if (dl + slash + strlen(name) + 1 > size) return -1;
    memcpy(buf, dir, dl);
    if (slash) buf[dl++] = '/';
    strcpy(buf + dl, name);
    return 0;
}

/* Rewrite a PATHSEP-separated path list for the add surfaces:
 * elements that are URLs register as remote directories and are
 * replaced by their cache mirrors. The list separator is also the
 * URL scheme separator, so elements are reassembled first
 * ("http" + "//host" + a bare port element). Returns a malloc'd
 * rewritten list, or NULL when the list names no URL at all (the
 * caller then uses the original string unchanged). kind is the
 * tinyc_url_ctx_add_dir kind: 0 include, 1 library. */
static char *url_rewrite_path_list(TCCState *s, const char *in, int kind)
{
    /* tcc_error_noabort expands to a state-entering call on s1 */
    TCCState *s1 = s;
    /* split into raw elements */
    char **elems = NULL;
    int nb = 0, i, saw_url = 0;
    const char *p = in;
    CString out;
    TinycUrlCtx *ctx;

    for (;;) {
        const char *sep = strchr(p, PATHSEP[0]);
        size_t len = sep ? (size_t)(sep - p) : strlen(p);
        char *e = tcc_malloc(len + 1);
        memcpy(e, p, len);
        e[len] = 0;
        dynarray_add(&elems, &nb, e);
        if (!sep) break;
        p = sep + 1;
    }
    /* reassemble URL elements split at the scheme colon */
    if (PATHSEP[0] == ':') {
        for (i = 0; i + 1 < nb; i++) {
            if ((strcmp(elems[i], "http") == 0 ||
                 strcmp(elems[i], "https") == 0) &&
                elems[i + 1][0] == '/' && elems[i + 1][1] == '/') {
                size_t need = strlen(elems[i]) + strlen(elems[i + 1]) + 2;
                char *merged = tcc_malloc(need);
                snprintf(merged, need, "%s:%s", elems[i], elems[i + 1]);
                tcc_free(elems[i]);
                tcc_free(elems[i + 1]);
                elems[i] = merged;
                memmove(&elems[i + 1], &elems[i + 2],
                        (nb - i - 2) * sizeof(char *));
                nb--;
                /* a bare port element may follow: "8733" or
                 * "8733/rest/of/path" */
                if (i + 1 < nb) {
                    const char *q = elems[i + 1];
                    size_t digits = 0;
                    while (q[digits] >= '0' && q[digits] <= '9') digits++;
                    if (digits > 0 && (q[digits] == '/' || q[digits] == 0)) {
                        need = strlen(elems[i]) + strlen(q) + 2;
                        merged = tcc_malloc(need);
                        snprintf(merged, need, "%s:%s", elems[i], q);
                        tcc_free(elems[i]);
                        tcc_free(elems[i + 1]);
                        elems[i] = merged;
                        memmove(&elems[i + 1], &elems[i + 2],
                                (nb - i - 2) * sizeof(char *));
                        nb--;
                    }
                }
            }
        }
    }
    for (i = 0; i < nb; i++)
        if (tinyc_url_is_url(elems[i])) { saw_url = 1; break; }
    if (!saw_url) {
        dynarray_reset(&elems, &nb);
        return NULL;
    }
    ctx = url_ctx_of(s);
    cstr_new(&out);
    for (i = 0; i < nb; i++) {
        const char *elem = elems[i];
        if (i) cstr_ccat(&out, PATHSEP[0]);
        if (tinyc_url_is_url(elem)) {
            const char *mirror = tinyc_url_ctx_add_dir(ctx, elem, kind);
            if (mirror)
                elem = mirror;
            else
                tcc_error_noabort(
                    "tinyc: cannot create a cache directory for '%s'", elem);
        }
        cstr_cat(&out, elem, -1);
    }
    cstr_ccat(&out, '\0');
    dynarray_reset(&elems, &nb);
    return out.data;
}

/* ---- include closure prefetch ------------------------------------ */

typedef struct {
    char **items;
    int nb, cap;
} UrlStrList;

static int url_sl_contains(UrlStrList *l, const char *s)
{
    int i;
    for (i = 0; i < l->nb; i++)
        if (strcmp(l->items[i], s) == 0) return 1;
    return 0;
}

static void url_sl_push(UrlStrList *l, const char *s)
{
    if (url_sl_contains(l, s)) return;
    if (l->nb == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 16;
        l->items = tcc_realloc(l->items, l->cap * sizeof(char *));
    }
    l->items[l->nb++] = tcc_strdup(s);
}

static void url_sl_free(UrlStrList *l)
{
    int i;
    for (i = 0; i < l->nb; i++) tcc_free(l->items[i]);
    tcc_free(l->items);
}

/* Read a whole file as text; NULL when it cannot be read or looks
 * binary (a NUL in the first bytes), in which case it carries no
 * scannable #include lines. */
static char *url_read_text(const char *path)
{
    FILE *f = fopen(path, "rb");
    long n;
    char *buf;
    size_t i, head;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    n = ftell(f);
    if (n < 0 || n > (64 << 20) || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = tcc_malloc(n + 1);
    if (n > 0 && fread(buf, 1, n, f) != (size_t)n) {
        tcc_free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    buf[n] = 0;
    head = n < 8192 ? (size_t)n : 8192;
    for (i = 0; i < head; i++)
        if (buf[i] == 0) { tcc_free(buf); return NULL; }
    return buf;
}

/* The attempt key for one fetch: the destination slot (the
 * destination directory relative to the cache root when it is
 * one of the cache's own slots, the directory itself otherwise)
 * and the full URL. An attempt is recorded against the landing
 * spot it was made for, so a fetch of one URL into one directory
 * never suppresses a fetch of the same URL into another. */
static void url_attempt_key(char *buf, size_t size, const char *dest_dir,
                            const char *full_url)
{
    const char *root = tinyc_url_cache_root();
    size_t rl = strlen(root);
    const char *slot = dest_dir;
    if (strncmp(dest_dir, root, rl) == 0 && dest_dir[rl] == '/')
        slot = dest_dir + rl + 1;
    snprintf(buf, size, "%s %s", slot, full_url);
}

/* Fetch one name into a network-backed directory, at most once
 * per (destination directory, name) pair per state. */
static int url_try_fetch(TinycUrlCtx *ctx, const char *base_url,
                         const char *dest_dir, const char *name,
                         char *dest_out, size_t dest_size)
{
    char *full = tinyc_url_join(base_url, name);
    char key[8192];
    int rc;
    if (!full) return 0;
    if (url_join_path(dest_out, dest_size, dest_dir, name) != 0) {
        tinyc_url_free(full);
        return 0;
    }
    url_attempt_key(key, sizeof key, dest_dir, full);
    if (tinyc_url_ctx_attempted(ctx, key)) {
        tinyc_url_free(full);
        return 0;
    }
    tinyc_url_ctx_note_attempt(ctx, key);
    rc = tinyc_url_fetch_to(full, dest_out);
    tinyc_url_free(full);
    return rc == TINYC_URL_OK;
}

/* Resolve one #include name the way the preprocessor will, in the
 * preprocessor's own order, fetching from a network-backed
 * directory when the name is missing there. A resolved (or newly
 * fetched) local path joins the scan queue. */
static void url_resolve_include(TCCState *s, const char *cur_dir,
                                const char *name, int quoted,
                                UrlStrList *queue)
{
    TinycUrlCtx *ctx = (TinycUrlCtx *)s->url_ctx;
    char buf[4096];
    int i;

    if (name[0] == '/' || (name[0] && name[1] == ':')) {
        if (url_path_exists(name)) url_sl_push(queue, name);
        return;
    }
    if (quoted && cur_dir) {
        const char *origin;
        if (url_join_path(buf, sizeof buf, cur_dir, name) == 0 &&
            url_path_exists(buf)) {
            url_sl_push(queue, buf);
            return;
        }
        origin = tinyc_url_ctx_origin(ctx, cur_dir);
        if (origin &&
            url_try_fetch(ctx, origin, cur_dir, name, buf, sizeof buf)) {
            url_sl_push(queue, buf);
            return;
        }
    }
    for (i = 0; i < s->nb_include_paths + s->nb_sysinclude_paths; i++) {
        const char *dir = i < s->nb_include_paths
            ? s->include_paths[i]
            : s->sysinclude_paths[i - s->nb_include_paths];
        const char *base;
        if (url_join_path(buf, sizeof buf, dir, name) == 0 &&
            url_path_exists(buf)) {
            url_sl_push(queue, buf);
            return;
        }
        base = tinyc_url_ctx_dir_url(ctx, dir);
        if (base &&
            url_try_fetch(ctx, base, dir, name, buf, sizeof buf)) {
            url_sl_push(queue, buf);
            return;
        }
    }
}

/* Scan one text for #include / #include_next lines and resolve
 * each name. Macro-computed include names cannot be enumerated
 * statically; those still fail at compile time exactly as before. */
static void url_scan_text(TCCState *s, const char *text,
                          const char *cur_dir, UrlStrList *queue)
{
    const char *p = text;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        const char *q = p, *qend = p + len;
        while (q < qend && (*q == ' ' || *q == '\t' || *q == '\r')) q++;
        if (q < qend && *q == '#') {
            q++;
            while (q < qend && (*q == ' ' || *q == '\t')) q++;
            if ((size_t)(qend - q) >= 7 && strncmp(q, "include", 7) == 0) {
                q += 7;
                if ((size_t)(qend - q) >= 5 && strncmp(q, "_next", 5) == 0)
                    q += 5;
                while (q < qend && (*q == ' ' || *q == '\t')) q++;
                if (q < qend && (*q == '"' || *q == '<')) {
                    int quoted = *q == '"';
                    char close = quoted ? '"' : '>';
                    const char *start = ++q;
                    while (q < qend && *q != close && *q != '\n') q++;
                    if (q < qend && *q == close && q > start) {
                        char name[1024];
                        size_t nl = (size_t)(q - start);
                        if (nl < sizeof name) {
                            memcpy(name, start, nl);
                            name[nl] = 0;
                            url_resolve_include(s, cur_dir, name,
                                                quoted, queue);
                        }
                    }
                }
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
}

/* Populate the network-backed directories with everything the
 * given roots include, transitively, before compilation starts.
 * root_file is a local source file (or NULL); root_text a source
 * string (or NULL). Does nothing at all unless a URL was added to
 * this state - states that never saw a URL keep the exact
 * behaviour they had. */
static void url_prefetch(TCCState *s, const char *root_file,
                         const char *root_text)
{
    UrlStrList queue = { NULL, 0, 0 }, scanned = { NULL, 0, 0 };
    int head = 0;
    if (!s->url_ctx) return;
    if (root_text)
        url_scan_text(s, root_text, NULL, &queue);
    if (root_file)
        url_sl_push(&queue, root_file);
    while (head < queue.nb && scanned.nb < 4096) {
        const char *path = queue.items[head++];
        char *text, dir[4096];
        if (url_sl_contains(&scanned, path)) continue;
        url_sl_push(&scanned, path);
        text = url_read_text(path);
        if (!text) continue;
        url_dirname(path, dir, sizeof dir);
        url_scan_text(s, text, dir, &queue);
        tcc_free(text);
    }
    url_sl_free(&queue);
    url_sl_free(&scanned);
}

/* ---- zip packages -------------------------------------------------- */

/* Unpack (or reuse) the package directory for a zip file.
 * key_seed identifies the package's origin: the URL it was
 * fetched from, or NULL for a local file, whose key is its
 * content hash. On success *names_out/*count_out receive the
 * entry names in package order (free with tinyc_url_free_names)
 * and the package directory is returned; NULL on failure, with
 * the reason in tinyc_url_last_error(). A package directory whose
 * entry list is already recorded is reused without unpacking
 * again. */
static const char *url_package_dir(TCCState *s, const char *zip_path,
                                   const char *key_seed,
                                   char ***names_out, int *count_out)
{
    char *key, *hash, dir[4096], entries_path[4400];
    (void)s;
    if (key_seed)
        hash = tinyc_url_hash_str(key_seed);
    else
        hash = tinyc_url_hash_file(zip_path);
    if (!hash) return NULL;
    snprintf(dir, sizeof dir, "%s/p/%s", tinyc_url_cache_root(), hash);
    tinyc_url_free(hash);
    snprintf(entries_path, sizeof entries_path, "%s/.tinyc-pkg-entries",
             dir);
    if (url_path_exists(entries_path)) {
        /* reuse: read the recorded entry list */
        int n = tinyc_url_read_name_list(entries_path, names_out);
        if (n < 0) return NULL;
        *count_out = n;
        return tcc_strdup(dir);
    }
    {
        int n = tinyc_url_unzip(zip_path, dir, names_out);
        if (n < 0) return NULL;
        *count_out = n;
        tinyc_url_write_name_list(entries_path, *names_out, n);
    }
    return tcc_strdup(dir);
}

static int url_ext_is(const char *name, const char *ext)
{
    size_t nl = strlen(name), el = strlen(ext);
    return nl >= el && strcmp(name + nl - el, ext) == 0;
}

/* Add a zip package's contents to the state by form. The package
 * directory joins the include and library paths, so headers and
 * libraries inside the package resolve by name. A package with
 * sources compiles them in package order (and, at run time, the
 * first source defining main is the program entry; a second one
 * reports the duplicate definition it is). A package without
 * sources but with a program stages that program for tcc_run,
 * with its libraries resolving inside the package. Otherwise the
 * package's archives and shared objects join as library units. */
static int url_add_package(TCCState *s, const char *zip_path,
                           const char *key_seed)
{
    TCCState *s1 = s; /* for tcc_error_noabort */
    char **names = NULL;
    int count = 0, i, has_src = 0;
    const char *dir = url_package_dir(s, zip_path, key_seed,
                                      &names, &count);
    const char *exec_name = NULL;
    int ret = 0;
    if (!dir) {
        tcc_error_noabort("%s", tinyc_url_last_error());
        return -1;
    }
    tcc_add_include_path(s, dir);
    tcc_add_library_path(s, dir);
    for (i = 0; i < count; i++) {
        char full[4400];
        snprintf(full, sizeof full, "%s/%s", dir, names[i]);
        if (url_ext_is(names[i], ".c") || url_ext_is(names[i], ".S") ||
            url_ext_is(names[i], ".s"))
            has_src = 1;
        if (!exec_name && tinyc_url_file_is_exec(full))
            exec_name = names[i];
    }
    if (has_src) {
        for (i = 0; i < count && ret == 0; i++) {
            char full[4400];
            int is_src = url_ext_is(names[i], ".c") ||
                         url_ext_is(names[i], ".S") ||
                         url_ext_is(names[i], ".s");
            int is_bin = url_ext_is(names[i], ".o") ||
                         url_ext_is(names[i], ".a") ||
                         url_ext_is(names[i], ".so") ||
                         url_ext_is(names[i], ".dll") ||
                         url_ext_is(names[i], ".dylib") ||
                         url_ext_is(names[i], ".def");
            if (!is_src && !is_bin) continue;
            snprintf(full, sizeof full, "%s/%s", dir, names[i]);
            ret = tcc_add_file_internal(s, full,
                                        s->filetype | AFF_PRINT_ERROR);
        }
    } else if (exec_name) {
        char full[4400];
        snprintf(full, sizeof full, "%s/%s", dir, exec_name);
        tinyc_url_ctx_stage_exec(url_ctx_of(s), full, dir);
    } else {
        for (i = 0; i < count && ret == 0; i++) {
            char full[4400];
            int is_bin = url_ext_is(names[i], ".o") ||
                         url_ext_is(names[i], ".a") ||
                         url_ext_is(names[i], ".so") ||
                         url_ext_is(names[i], ".dll") ||
                         url_ext_is(names[i], ".dylib") ||
                         url_ext_is(names[i], ".def");
            if (!is_bin) continue;
            snprintf(full, sizeof full, "%s/%s", dir, names[i]);
            ret = tcc_add_file_internal(s, full,
                                        s->filetype | AFF_PRINT_ERROR);
        }
    }
    tinyc_url_free_names(names, count);
    return ret;
}
#endif /* TINYC_HAVE_URL */

/********************************************************/
/* warning / error */

/* warn_... option bits */
#define WARN_ON  1 /* warning is on (-Woption) */
#define WARN_ERR 2 /* warning is an error (-Werror=option) */
#define WARN_NOE 4 /* warning is not an error (-Wno-error=option) */

/* error1() modes */
enum { ERROR_WARN, ERROR_NOABORT, ERROR_ERROR };

static void error1(int mode, const char *fmt, va_list ap)
{
    BufferedFile **pf, *f;
    TCCState *s1 = tcc_state;
    CString cs;
    int line = 0;

    tcc_exit_state(s1);

    if (mode == ERROR_WARN) {
        if (s1->warn_error)
            mode = ERROR_ERROR;
        if (s1->warn_num) {
            /* handle tcc_warning_c(warn_option)(fmt, ...) */
            int wopt = *(&s1->warn_none + s1->warn_num);
            s1->warn_num = 0;
            if (0 == (wopt & WARN_ON))
                return;
            if (wopt & WARN_ERR)
                mode = ERROR_ERROR;
            if (wopt & WARN_NOE)
                mode = ERROR_WARN;
        }
        if (s1->warn_none)
            return;
    }

    cstr_new(&cs);
    if (fmt[0] == '%' && fmt[1] == 'i' && fmt[2] == ':')
        line = va_arg(ap, int), fmt += 3;
    f = NULL;
    if (s1->error_set_jmp_enabled) { /* we're called while parsing a file */
        /* use upper file if inline ":asm:" or token ":paste:" */
        for (f = file; f && f->filename[0] == ':'; f = f->prev)
            ;
    }
    if (f) {
        for(pf = s1->include_stack; pf < s1->include_stack_ptr; pf++)
            cstr_printf(&cs, "In file included from %s:%d:\n",
                (*pf)->filename, (*pf)->line_num - 1);
        if (0 == line)
            line = f->line_num - ((tok_flags & TOK_FLAG_BOL) && !macro_ptr);
        cstr_printf(&cs, "%s:%d: ", f->filename, line);
    } else if (s1->current_filename) {
        cstr_printf(&cs, "%s: ", s1->current_filename);
    } else {
        cstr_printf(&cs, "tcc: ");
    }
    cstr_printf(&cs, mode == ERROR_WARN ? "warning: " : "error: ");
    if (pp_expr > 1)
        pp_error(&cs); /* special handler for preprocessor expression errors */
    else
        cstr_vprintf(&cs, fmt, ap);
    if (!s1->error_func) {
        /* default case: stderr */
        if (s1 && s1->output_type == TCC_OUTPUT_PREPROCESS && s1->ppfp == stdout)
            printf("\n"); /* print a newline during tcc -E */
        fflush(stdout); /* flush -v output */
        fprintf(stderr, "%s\n", (char*)cs.data);
        fflush(stderr); /* print error/warning now (win32) */
    } else {
        s1->error_func(s1->error_opaque, (char*)cs.data);
    }
    cstr_free(&cs);
    if (mode != ERROR_WARN)
        s1->nb_errors++;
    if (mode == ERROR_ERROR && s1->error_set_jmp_enabled) {
        while (nb_stk_data)
            tcc_free(*(void**)stk_data[--nb_stk_data]);
        TCC_ERROR_LONGJMP(s1->error_jmp_buf, 1);
    }
}

LIBTCCAPI void tcc_set_error_func(TCCState *s, void *error_opaque, TCCErrorFunc *error_func)
{
    s->error_opaque = error_opaque;
    s->error_func = error_func;
}

/* error without aborting current compilation */
PUB_FUNC int _tcc_error_noabort(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    error1(ERROR_NOABORT, fmt, ap);
    va_end(ap);
    return -1;
}

#undef _tcc_error
PUB_FUNC void _tcc_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    error1(ERROR_ERROR, fmt, ap);
    exit(1);
}
#define _tcc_error use_tcc_error_noabort

PUB_FUNC void _tcc_warning(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    error1(ERROR_WARN, fmt, ap);
    va_end(ap);
}


/********************************************************/
/* I/O layer */

ST_FUNC void tcc_open_bf(TCCState *s1, const char *filename, int initlen)
{
    BufferedFile *bf;
    int buflen = initlen ? initlen : IO_BUF_SIZE;

    bf = tcc_mallocz(sizeof(BufferedFile) + buflen);
    bf->buf_ptr = bf->buffer;
    bf->buf_end = bf->buffer + initlen;
    bf->buf_end[0] = CH_EOB; /* put eob symbol */
    pstrcpy(bf->filename, sizeof(bf->filename), filename);
#ifdef _WIN32
    normalize_slashes(bf->filename);
#endif
    bf->true_filename = bf->filename;
    bf->line_num = 1;
    bf->ifdef_stack_ptr = s1->ifdef_stack_ptr;
    bf->fd = -1;
    bf->prev = file;
    bf->prev_tok_flags = tok_flags;
    file = bf;
    tok_flags = TOK_FLAG_BOL | TOK_FLAG_BOF;
}

ST_FUNC void tcc_close(void)
{
    TCCState *s1 = tcc_state;
    BufferedFile *bf = file;
    if (bf->fd > 0) {
        close(bf->fd);
        total_lines += bf->line_num - 1;
    }
    if (bf->true_filename != bf->filename)
        tcc_free(bf->true_filename);
    file = bf->prev;
    tok_flags = bf->prev_tok_flags;
    tcc_free(bf);
}

static int _tcc_open(TCCState *s1, const char *filename)
{
    int fd;
    if (strcmp(filename, "-") == 0)
        fd = 0, filename = "<stdin>";
    else
        fd = open(filename, O_RDONLY | O_BINARY);
    if ((s1->verbose == 2 && fd >= 0) || s1->verbose == 3)
        printf("%s %*s%s\n", fd < 0 ? "nf":"->",
               (int)(s1->include_stack_ptr - s1->include_stack), "", filename);
    return fd;
}

ST_FUNC int tcc_open(TCCState *s1, const char *filename)
{
    int fd = _tcc_open(s1, filename);
    if (fd < 0)
        return -1;
    tcc_open_bf(s1, filename, 0);
    file->fd = fd;
    return 0;
}

/* compile the file opened in 'file'. Return non zero if errors. */
static int tcc_compile(TCCState *s1, int filetype, const char *str, int fd)
{
    /* Here we enter the code section where we use the global variables for
       parsing and code generation (tccpp.c, tccgen.c, <target>-gen.c).
       Other threads need to wait until we're done.

       Alternatively we could use thread local storage for those global
       variables, which may or may not have advantages */

    tcc_enter_state(s1);
    s1->error_set_jmp_enabled = 1;

    if (TCC_ERROR_SETJMP(s1->error_jmp_buf) == 0) {

        if (fd == -1) {
            int len = strlen(str);
            tcc_open_bf(s1, "<string>", len);
            memcpy(file->buffer, str, len);
        } else {
            tcc_open_bf(s1, str, 0);
            file->fd = fd;
        }

        preprocess_start(s1, filetype);
        tccgen_init(s1);

        if (s1->output_type == TCC_OUTPUT_PREPROCESS) {
            tcc_preprocess(s1);
        } else {
            tccelf_begin_file(s1);
            if (filetype & (AFF_TYPE_ASM | AFF_TYPE_ASMPP)) {
                tcc_assemble(s1, !!(filetype & AFF_TYPE_ASMPP));
            } else {
                tccgen_compile(s1);
            }
            tccelf_end_file(s1);
        }
    }
    tccgen_finish(s1);
    preprocess_end(s1);
    s1->error_set_jmp_enabled = 0;
    tcc_exit_state(s1);
    return s1->nb_errors != 0 ? -1 : 0;
}

LIBTCCAPI int tcc_compile_string(TCCState *s, const char *str)
{
#ifdef TINYC_HAVE_URL
    url_prefetch(s, NULL, str);
#endif
    return tcc_compile(s, s->filetype, str, -1);
}

/* define a preprocessor symbol. value can be NULL, sym can be "sym=val" */
LIBTCCAPI void tcc_define_symbol(TCCState *s1, const char *sym, const char *value)
{
    const char *eq;
    if (NULL == (eq = strchr(sym, '=')))
        eq = strchr(sym, 0);
    if (NULL == value)
        value = *eq ? eq + 1 : "1";
    cstr_printf(&s1->cmdline_defs, "#define %.*s %s\n", (int)(eq-sym), sym, value);
}

/* undefine a preprocessor symbol */
LIBTCCAPI void tcc_undefine_symbol(TCCState *s1, const char *sym)
{
    cstr_printf(&s1->cmdline_defs, "#undef %s\n", sym);
}


LIBTCCAPI TCCState *tcc_new(void)
{
    TCCState *s;

    s = tcc_mallocz(sizeof(TCCState));
#ifdef MEM_DEBUG
    tcc_memcheck(1);
#endif

#undef gnu_ext
    s->gnu_ext = 1;
    s->tcc_ext = 1;
    s->nocommon = 1;
    s->dollars_in_identifiers = 1; /*on by default like in gcc/clang*/
    s->cversion = 199901; /* default unless -std=c11 is supplied */
    s->warn_implicit_function_declaration = 1;
    s->warn_discarded_qualifiers = 1;
    s->ms_extensions = 1;
    s->unwind_tables = 1;
#ifdef TARGETOS_NONE
    /* a flat image has no unwinder: unwind tables are metadata
       for an OS runtime that does not exist on a cpu-only
       target, so they are not generated */
    s->unwind_tables = 0;
#endif

#ifdef CHAR_IS_UNSIGNED
    s->char_is_unsigned = 1;
#endif
#ifdef TCC_TARGET_I386
    s->seg_size = 32;
#endif
    /* enable this if you want symbols with leading underscore on windows: */
#if defined TCC_TARGET_MACHO /* || defined TCC_TARGET_PE */
    s->leading_underscore = 1;
#endif
#ifdef TCC_ARM_HARDFLOAT
    s->float_abi = ARM_HARD_FLOAT;
#endif
    /* architectural defaults of the target feature word (-march=
       refines it, see tcc_parse_march) */
#if defined TCC_TARGET_X86_64
    s->target_features = TFEAT_SSE | TFEAT_SSE2;
#elif defined TCC_TARGET_ARM64
    s->target_features = TFEAT_NEON;
#endif
#if defined TCC_TARGET_ARM64 && defined TCC_TARGET_PE
    s->pe_dll_characteristics = 0x8160;
#endif
#ifdef CONFIG_NEW_DTAGS
    s->enable_new_dtags = 1;
#endif
    s->ppfp = stdout;
    /* might be used in error() before preprocess_start() */
    s->include_stack_ptr = s->include_stack;

    tcc_set_lib_path(s, CONFIG_TCCDIR);
#ifdef CONFIG_TCC_SWITCHES /* predefined options */
    tcc_set_options(s, CONFIG_TCC_SWITCHES);
#endif
    return s;
}

/* the target feature word with the command-line feature switches
   applied: -mno-sse removes the x86 SIMD features (scalar float
   code then uses the x87, and the feature macros must not claim
   them either).  The predefined macros and the vector builtins'
   required-feature checks both read the word through here. */
ST_FUNC unsigned tcc_effective_features(TCCState *s)
{
    unsigned f = s->target_features;
#ifdef TCC_TARGET_X86_64
    if (s->nosse)
        f = 0;
#endif
    return f;
}

static const struct { unsigned bit; const char *name; } tcc_feature_names[] = {
#if defined TCC_TARGET_X86_64
    { TFEAT_SSE, "SSE" }, { TFEAT_SSE2, "SSE2" },
    { TFEAT_SSE3, "SSE3" }, { TFEAT_SSSE3, "SSSE3" }, { TFEAT_SSE41, "SSE4.1" },
    { TFEAT_SSE42, "SSE4.2" }, { TFEAT_AVX, "AVX" },
    { TFEAT_AVX2, "AVX2" }, { TFEAT_FMA, "FMA" },
    { TFEAT_F16C, "F16C" }, { TFEAT_AVX512F, "AVX512F" },
    { TFEAT_AVX512BW, "AVX512BW" }, { TFEAT_AVX512DQ, "AVX512DQ" },
    { TFEAT_AVX512VL, "AVX512VL" }, { TFEAT_AVX512CD, "AVX512CD" },
    { TFEAT_AVX512VBMI, "AVX512VBMI" }, { TFEAT_AVX512VNNI, "AVX512VNNI" },
    { TFEAT_AES, "AES" }, { TFEAT_PCLMUL, "PCLMUL" },
    { TFEAT_SHA, "SHA" },
#elif defined TCC_TARGET_ARM64
    { TFEAT_NEON, "NEON" }, { TFEAT_DOTPROD, "DOTPROD" },
    { TFEAT_CRYPTO, "CRYPTO" },
#elif defined TCC_TARGET_RISCV64
    { TFEAT_V, "V" },
#endif
    { 0, NULL }
};

ST_FUNC const char *tcc_feature_name(unsigned bit)
{
    int i;
    for (i = 0; tcc_feature_names[i].name; i++)
        if (tcc_feature_names[i].bit == bit)
            return tcc_feature_names[i].name;
    return "?";
}

/* write the names of the features in f as "SSE, SSE2" into buf */
ST_FUNC void tcc_describe_features(TCCState *s, char *buf, int bufsize)
{
    unsigned f = tcc_effective_features(s);
    int i, n = 0;
    if (bufsize > 0)
        buf[0] = 0;
    for (i = 0; tcc_feature_names[i].name; i++) {
        if (f & tcc_feature_names[i].bit) {
            n += snprintf(buf + n, bufsize > n ? bufsize - n : 0,
                          "%s%s", n ? ", " : "", tcc_feature_names[i].name);
            if (n >= bufsize)
                break;
        }
    }
    if (!n && bufsize > 4)
        strcpy(buf, "none");
}

/* Parse the -march= argument into the target feature word.  The
   spelling is the target architecture's own: x86-64 micro-
   architecture levels and extension names on x86_64, armv8-a style
   versions with +-separated extensions on arm64, the ISA string on
   riscv64.  An unknown component is an error naming the component:
   a misspelled level must never silently compile at another one. */
static int tcc_parse_march(TCCState *s, const char *arg)
{
    TCCState *s1 = s; /* for the tcc_error_noabort macro */
    char buf[160];
    char *p, *tok;
    unsigned f = 0;

    if (*arg == '=')
        arg++;
    if (strlen(arg) >= sizeof(buf))
        return tcc_error_noabort("-march argument too long: '%s'", arg);
    strcpy(buf, arg);

#if defined TCC_TARGET_X86_64
    {
        static const struct { const char *name; unsigned bits; }
        levels[] = {
            { "x86-64",    TFEAT_SSE | TFEAT_SSE2 },
            { "x86-64-v2", TFEAT_SSE | TFEAT_SSE2 | TFEAT_SSSE3 |
                           TFEAT_SSE41 | TFEAT_SSE42 },
            { "x86-64-v3", TFEAT_SSE | TFEAT_SSE2 | TFEAT_SSSE3 |
                           TFEAT_SSE41 | TFEAT_SSE42 | TFEAT_AVX |
                           TFEAT_AVX2 | TFEAT_FMA | TFEAT_F16C },
            { "x86-64-v4", TFEAT_SSE | TFEAT_SSE2 | TFEAT_SSSE3 |
                           TFEAT_SSE41 | TFEAT_SSE42 | TFEAT_AVX |
                           TFEAT_AVX2 | TFEAT_FMA | TFEAT_F16C |
                           TFEAT_AVX512F | TFEAT_AVX512BW |
                           TFEAT_AVX512DQ | TFEAT_AVX512VL |
                           TFEAT_AVX512CD },
            { NULL, 0 }
        };
        static const struct { const char *name; unsigned bit; }
        exts[] = {
            { "sse", TFEAT_SSE }, { "sse2", TFEAT_SSE2 },
            { "sse3", TFEAT_SSE3 }, { "ssse3", TFEAT_SSSE3 }, { "sse4.1", TFEAT_SSE41 },
            { "sse4.2", TFEAT_SSE42 }, { "avx", TFEAT_AVX },
            { "avx2", TFEAT_AVX2 }, { "fma", TFEAT_FMA },
            { "f16c", TFEAT_F16C }, { "avx512f", TFEAT_AVX512F },
            { "avx512bw", TFEAT_AVX512BW }, { "avx512dq", TFEAT_AVX512DQ },
            { "avx512vl", TFEAT_AVX512VL }, { "avx512cd", TFEAT_AVX512CD },
            { "avx512vbmi", TFEAT_AVX512VBMI },
            { "avx512vnni", TFEAT_AVX512VNNI },
            { "aes", TFEAT_AES }, { "pclmul", TFEAT_PCLMUL },
            { "sha", TFEAT_SHA },
            { NULL, 0 }
        };
        int i, found;
        for (p = buf; ; p = NULL) {
            tok = strtok(p, "+,");
            if (!tok)
                break;
            found = 0;
            for (i = 0; levels[i].name; i++)
                if (!strcmp(tok, levels[i].name)) {
                    f = levels[i].bits;
                    found = 1;
                    break;
                }
            if (!found)
                for (i = 0; exts[i].name; i++)
                    if (!strcmp(tok, exts[i].name)) {
                        f |= exts[i].bit;
                        found = 1;
                        break;
                    }
            if (!found)
                return tcc_error_noabort(
                    "unknown -march component '%s' for target x86-64", tok);
        }
        /* extension implications, so the word always describes a
           level a real processor could have: every AVX-512 group
           is an extension of AVX-512F */
        if (f & (TFEAT_AVX512BW | TFEAT_AVX512DQ | TFEAT_AVX512VL |
                 TFEAT_AVX512CD | TFEAT_AVX512VBMI | TFEAT_AVX512VNNI))
            f |= TFEAT_AVX512F;
        if (f & TFEAT_AVX512F)
            f |= TFEAT_AVX2;
        if (f & (TFEAT_AVX2 | TFEAT_FMA | TFEAT_F16C))
            f |= TFEAT_AVX;
        if (f & TFEAT_AVX)
            f |= TFEAT_SSE42;
        if (f & TFEAT_SSE42)
            f |= TFEAT_SSE41;
        /* the crypto extensions live in the SSE encoding space:
           their instructions need the SSE2 baseline, nothing more
           (they are part of no micro-architecture level) */
        if (f & (TFEAT_AES | TFEAT_PCLMUL | TFEAT_SHA))
            f |= TFEAT_SSE2;
        if (f & TFEAT_SSE41)
            f |= TFEAT_SSSE3;
        if (f & TFEAT_SSSE3)
            f |= TFEAT_SSE3;
        if (f & TFEAT_SSE3)
            f |= TFEAT_SSE2;
        if (f & TFEAT_SSE2)
            f |= TFEAT_SSE;
    }
    s->target_features = f;
    return 0;
#elif defined TCC_TARGET_ARM64
    {
        int i, found;
        static const char *const versions[] = {
            "armv8-a", "armv8.1-a", "armv8.2-a", "armv8.3-a",
            "armv8.4-a", "armv8.5-a", NULL
        };
        for (p = buf; ; p = NULL) {
            tok = strtok(p, "+");
            if (!tok)
                break;
            found = 0;
            for (i = 0; versions[i]; i++)
                if (!strcmp(tok, versions[i])) {
                    f = TFEAT_NEON;
                    /* the dot product instructions are mandatory
                       from armv8.4-a on */
                    if (i >= 4)
                        f |= TFEAT_DOTPROD;
                    found = 1;
                    break;
                }
            if (!found && !strcmp(tok, "dotprod")) {
                f |= TFEAT_DOTPROD;
                found = 1;
            }
            if (!found && !strcmp(tok, "crypto")) {
                f |= TFEAT_CRYPTO;
                found = 1;
            }
            if (!found && (!strcmp(tok, "neon") || !strcmp(tok, "simd"))) {
                f |= TFEAT_NEON;
                found = 1;
            }
            if (!found)
                return tcc_error_noabort(
                    "unknown -march component '%s' for target arm64", tok);
        }
        if (f & (TFEAT_DOTPROD | TFEAT_CRYPTO))
            f |= TFEAT_NEON; /* NEON is not optional on arm64 */
    }
    s->target_features = f;
    return 0;
#elif defined TCC_TARGET_RISCV64
    {
        char *q;
        int vlen = 0;
        (void)p; (void)tok;
        if (strncmp(buf, "rv64", 4) != 0)
            return tcc_error_noabort(
                "unknown -march string '%s' for target riscv64", arg);
        q = buf + 4;
        /* single-letter extensions up to the first '_' */
        while (*q && *q != '_') {
            char c = *q++;
            if (c == 'v')
                f |= TFEAT_V;
            else if (c == 'g')
                ; /* imafd_zicsr_zifencei: no feature bit */
            else if (!strchr("imafdcbhljnpqstx", c))
                return tcc_error_noabort(
                    "unknown -march component '%c' for target riscv64", c);
        }
        /* multi-letter extensions, '_' separated */
        while (*q == '_') {
            char *start = ++q;
            while (*q && *q != '_')
                q++;
            if (q - start >= 4 && !strncmp(start, "zvl", 3) &&
                start[q - start - 1] == 'b') {
                vlen = atoi(start + 3);
                if (vlen < 32 || (vlen & (vlen - 1)) != 0)
                    return tcc_error_noabort(
                        "bad zvl value in -march string '%s'", arg);
            } else if (*start != 'z' && *start != 'x' && *start != 's')
                return tcc_error_noabort(
                    "unknown -march component '%.*s' for target riscv64",
                    (int)(q - start), start);
        }
        if (f & TFEAT_V)
            s->target_vlen_min = vlen ? vlen : 128;
    }
    s->target_features = f;
    return 0;
#else
    (void)s; (void)buf; (void)p; (void)tok; (void)f;
    return tcc_error_noabort("-march is not supported for this target");
#endif
}

LIBTCCAPI void tcc_delete(TCCState *s1)
{
    /* free sections */
    tccelf_delete(s1);

    /* free library paths */
    dynarray_reset(&s1->library_paths, &s1->nb_library_paths);
    dynarray_reset(&s1->crt_paths, &s1->nb_crt_paths);

    /* free include paths */
    dynarray_reset(&s1->include_paths, &s1->nb_include_paths);
    dynarray_reset(&s1->sysinclude_paths, &s1->nb_sysinclude_paths);

    tcc_free(s1->tcc_lib_path);
    tcc_free(s1->soname);
    tcc_free(s1->rpath);
    tcc_free(s1->elfint);
    tcc_free(s1->elf_entryname);
    tcc_free(s1->init_symbol);
    tcc_free(s1->fini_symbol);
    tcc_free(s1->mapfile);
    tcc_free(s1->outfile);
    tcc_free(s1->deps_outfile);
#if defined TCC_TARGET_MACHO
    tcc_free(s1->install_name);
#endif
    dynarray_reset(&s1->files, &s1->nb_files);
    dynarray_reset(&s1->target_deps, &s1->nb_target_deps);
    dynarray_reset(&s1->pragma_libs, &s1->nb_pragma_libs);
    dynarray_reset(&s1->argv, &s1->argc);
    dynarray_reset(&s1->link_argv, &s1->link_argc);
    cstr_free(&s1->cmdline_defs);
    cstr_free(&s1->cmdline_incl);
    tcc_free(s1->dState);
#ifdef TCC_IS_NATIVE
    /* free runtime memory */
    tcc_run_free(s1);
#endif
    /* free loaded dlls array */
    dynarray_reset(&s1->loaded_dlls, &s1->nb_loaded_dlls);
#ifdef TINYC_HAVE_URL
    if (s1->url_ctx) {
        tinyc_url_ctx_free((TinycUrlCtx *)s1->url_ctx);
        s1->url_ctx = NULL;
    }
#endif
    /* free the host symbol registry (names are tcc_strdup'ed) */
    dynarray_reset(&s1->host_sym_names, &s1->nb_host_syms);
    tcc_free(s1->host_sym_values);
    s1->host_sym_values = NULL;
    tcc_free(s1);
#ifdef MEM_DEBUG
    tcc_memcheck(-1);
#endif
}

/* The GCC toolchain keeps the link-time names of its runtime
   libraries (libgcc.a, libgcc_s.so, libatomic.a, ...) in a private
   directory, /usr/lib/gcc/<triplet>/<version> -- Debian cross
   toolchains use /usr/lib/gcc-cross/<triplet>/<version> instead.
   No baked default path covers it.  Probe the version
   directories that actually exist for this
   target's triplet and append them, newest first, at the end of
   the default library paths: -l resolution keeps its order
   (bundled sysroot, then the baked system directories, then this
   fallback), and paths the user added stay ahead of all defaults.
   The triplet is read back from the baked system paths
   ("/usr/lib/<triplet>" or "/usr/<triplet>/lib"); a target whose
   baked paths name no triplet gets no fallback.  PE targets use
   the system directory, Mach-O targets the SDK path and Android
   targets the NDK layout, none of which is a GCC triplet
   directory, and the wasm32 target has no host directories at
   all, so the probe is compiled only for the remaining ELF
   targets. */
#if !defined TCC_TARGET_PE && !defined TCC_TARGET_MACHO \
    && !defined TCC_TARGET_WASM32 && !TARGETOS_ANDROID
#include <dirent.h>
#include <sys/stat.h>

static int tcc_gcc_vercmp(const void *pa, const void *pb)
{
    const char *a = *(char *const *)pa, *b = *(char *const *)pb;
    /* newest first: compare dot-separated components, digit runs
       numerically, anything else bytewise */
    while (*a || *b) {
        if ((*a >= '0' && *a <= '9') && (*b >= '0' && *b <= '9')) {
            long na = 0, nb = 0;
            while (*a >= '0' && *a <= '9')
                na = na * 10 + (*a++ - '0');
            while (*b >= '0' && *b <= '9')
                nb = nb * 10 + (*b++ - '0');
            if (na != nb)
                return na > nb ? -1 : 1;
        } else {
            if (*a != *b)
                return (unsigned char)*a > (unsigned char)*b ? -1 : 1;
            if (*a)
                a++;
            if (*b)
                b++;
        }
    }
    return 0;
}

static void tcc_add_gcc_toolchain_paths(TCCState *s)
{
    char triplet[128], base[1024], buf[4096];
    int i, n;
    size_t len;

    triplet[0] = 0;
    for (i = 0; i < s->nb_library_paths && !triplet[0]; i++) {
        const char *p = s->library_paths[i], *rest;
        if (strncmp(p, "/usr/lib/", 9) == 0) {
            rest = p + 9;
            if (!strchr(rest, '/') && strchr(rest, '-')
                && strlen(rest) < sizeof triplet)
                strcpy(triplet, rest);
        } else if (strncmp(p, "/usr/", 5) == 0) {
            /* "/usr/<triplet>/lib": the middle is the triplet */
            rest = p + 5;
            len = strlen(rest);
            if (len > 4 && strcmp(rest + len - 4, "/lib") == 0) {
                char mid[128];
                if (len - 4 < sizeof mid) {
                    memcpy(mid, rest, len - 4);
                    mid[len - 4] = 0;
                    if (!strchr(mid, '/') && strchr(mid, '-')
                        && strlen(mid) < sizeof triplet)
                        strcpy(triplet, mid);
                }
            }
        }
    }
    if (!triplet[0])
        return;

    for (n = 0; n < 2; n++) {
        DIR *dir;
        struct dirent *de;
        char *names[128];
        int nb = 0, j;

        snprintf(base, sizeof base, "%s/%s",
                 n == 0 ? "/usr/lib/gcc" : "/usr/lib/gcc-cross", triplet);
        dir = opendir(base);
        if (!dir)
            continue;
        while ((de = readdir(dir)) != NULL && nb < 128) {
            struct stat st;
            if (de->d_name[0] == '.')
                continue;
            snprintf(buf, sizeof buf, "%s/%s", base, de->d_name);
            if (stat(buf, &st) == 0 && S_ISDIR(st.st_mode))
                names[nb++] = tcc_strdup(de->d_name);
        }
        closedir(dir);
        qsort(names, nb, sizeof *names, tcc_gcc_vercmp);
        for (j = 0; j < nb; j++) {
            int k, dup = 0;
            snprintf(buf, sizeof buf, "%s/%s", base, names[j]);
            for (k = 0; k < s->nb_library_paths; k++)
                if (strcmp(s->library_paths[k], buf) == 0)
                    dup = 1;
            if (!dup)
                tcc_add_library_path(s, buf);
            tcc_free(names[j]);
        }
    }
}
#else
static void tcc_add_gcc_toolchain_paths(TCCState *s)
{
    (void)s;
}
#endif

LIBTCCAPI int tcc_set_output_type(TCCState *s, int output_type)
{
#ifdef CONFIG_TCC_PIE
    if (output_type == TCC_OUTPUT_EXE)
        output_type |= TCC_OUTPUT_DYN;
#endif
    s->output_type = output_type;

    if (!s->nostdinc) {
        /* default include paths */
        /* -isystem paths have already been handled */
        tcc_add_sysinclude_path(s, CONFIG_TCC_SYSINCLUDEPATHS);
    }

    if (output_type == TCC_OUTPUT_PREPROCESS) {
        s->do_debug = 0;
        return 0;
    }

    /* add sections */
    tccelf_new(s);

    if (output_type == TCC_OUTPUT_OBJ) {
        /* always elf for objects */
        s->output_format = TCC_OUTPUT_FORMAT_ELF;
        return 0;
    }

    if (!s->nostdlib_paths) {
        tcc_add_library_path(s, CONFIG_TCC_LIBPATHS);
#ifndef TARGETOS_NONE
        /* a cpu-only target has no host toolchain directories to
           fall back to: its baked paths name no triplet, and its
           library space is exactly its own sysroot */
        tcc_add_gcc_toolchain_paths(s);
#endif
    }

#ifdef TCC_TARGET_PE
# ifdef TCC_IS_NATIVE
    /* allow linking with system dll's directly */
    tcc_add_systemdir(s);
# endif

#elif defined TCC_TARGET_MACHO
# ifdef TCC_IS_NATIVE
    tcc_add_macos_sdkpath(s);
# endif

#else
    /* paths for crt objects */
    tcc_split_path(s, &s->crt_paths, &s->nb_crt_paths, CONFIG_TCC_CRTPREFIX);
    if (output_type != TCC_OUTPUT_MEMORY && !s->nostdlib)
#ifdef TARGETOS_NONE
        /* no crt exists for a cpu-only target: the start shim is
           the only support object linked ahead of the program */
        tccflat_add_start(s); /* may produce errors */
#else
        tccelf_add_crtbegin(s); /* may produce errors */
#endif
#endif
    return s->nb_errors ? -1 : 0;
}

LIBTCCAPI int tcc_add_include_path(TCCState *s, const char *pathname)
{
#ifdef TINYC_HAVE_URL
    char *rw = url_rewrite_path_list(s, pathname, 0);
    if (rw) {
        tcc_split_path(s, &s->include_paths, &s->nb_include_paths, rw);
        tcc_free(rw);
        return 0;
    }
#endif
    tcc_split_path(s, &s->include_paths, &s->nb_include_paths, pathname);
    return 0;
}

LIBTCCAPI int tcc_add_sysinclude_path(TCCState *s, const char *pathname)
{
#ifdef TINYC_HAVE_URL
    char *rw = url_rewrite_path_list(s, pathname, 0);
    if (rw) {
        tcc_split_path(s, &s->sysinclude_paths, &s->nb_sysinclude_paths, rw);
        tcc_free(rw);
        return 0;
    }
#endif
    tcc_split_path(s, &s->sysinclude_paths, &s->nb_sysinclude_paths, pathname);
    return 0;
}

LIBTCCAPI int tcc_add_library_path(TCCState *s, const char *pathname)
{
#ifdef TINYC_HAVE_URL
    char *rw = url_rewrite_path_list(s, pathname, 1);
    if (rw) {
        tcc_split_path(s, &s->library_paths, &s->nb_library_paths, rw);
        tcc_free(rw);
        return 0;
    }
#endif
    tcc_split_path(s, &s->library_paths, &s->nb_library_paths, pathname);
    return 0;
}

LIBTCCAPI void tcc_set_lib_path(TCCState *s, const char *path)
{
    tcc_set_str(&s->tcc_lib_path, path);
}

/* add/update a 'DLLReference', Just find if level == -1  */
ST_FUNC DLLReference *tcc_add_dllref(TCCState *s1, const char *dllname, int level)
{
    DLLReference *ref = NULL;
    int i;
    for (i = 0; i < s1->nb_loaded_dlls; i++)
        if (0 == strcmp(s1->loaded_dlls[i]->name, dllname)) {
            ref = s1->loaded_dlls[i];
            break;
        }
    if (level == -1)
        return ref;
    if (ref) {
        if (level < ref->level)
            ref->level = level;
        ref->found = 1;
        return ref;
    }
    ref = tcc_mallocz(sizeof(DLLReference) + strlen(dllname));
    strcpy(ref->name, dllname);
    dynarray_add(&s1->loaded_dlls, &s1->nb_loaded_dlls, ref);
    ref->level = level;
    ref->index = s1->nb_loaded_dlls;
    return ref;
}

static int tcc_add_binary(TCCState *s1, int flags, const char *filename, int fd)
{
    ElfW(Ehdr) ehdr;
    int obj_type;
    const char *saved_filename = s1->current_filename;
    int ret = 0;

    s1->current_filename = filename;
    obj_type = tcc_object_type(fd, &ehdr);
    lseek(fd, 0, SEEK_SET);

    switch (obj_type) {

    case AFF_BINTYPE_REL:
        ret = tcc_load_object_file(s1, fd, 0);
        break;

    case AFF_BINTYPE_AR:
        ret = tcc_load_archive(s1, fd, !(flags & AFF_WHOLE_ARCHIVE));
        break;

#if defined TCC_TARGET_UNIX
    case AFF_BINTYPE_DYN:
        if (s1->output_type == TCC_OUTPUT_MEMORY) {
#ifdef TCC_IS_NATIVE
            void* dl = dlopen(filename, RTLD_GLOBAL | RTLD_LAZY);
            if (dl)
                tcc_add_dllref(s1, filename, 0)->handle = dl;
            else
                ret = FILE_NOT_RECOGNIZED;
#endif
        } else
            ret = tcc_load_dll(s1, fd, filename, (flags & AFF_REFERENCED_DLL) != 0);
        break;

    default:
        /* as GNU ld, consider it is an ld script if not recognized */
        ret = tcc_load_ldscript(s1, fd);
        break;

#elif defined TCC_TARGET_MACHO
    case AFF_BINTYPE_DYN:
    case_dyn_or_tbd:
        if (s1->output_type == TCC_OUTPUT_MEMORY) {
#ifdef TCC_IS_NATIVE
            void* dl;
            const char* soname = filename;
            char *tmp = 0;
            if (obj_type != AFF_BINTYPE_DYN) {
                tmp = macho_tbd_soname(fd);
                if (tmp)
                    soname = tmp;
            }
            dl = dlopen(soname, RTLD_GLOBAL | RTLD_LAZY);
            if (dl)
                tcc_add_dllref(s1, soname, 0)->handle = dl;
            else
                ret = FILE_NOT_RECOGNIZED;
	    tcc_free(tmp);
#endif
        } else if (obj_type == AFF_BINTYPE_DYN) {
            ret = macho_load_dll(s1, fd, filename, (flags & AFF_REFERENCED_DLL) != 0);
        } else {
            ret = macho_load_tbd(s1, fd, filename, (flags & AFF_REFERENCED_DLL) != 0);
        }
        if (ret)
            ret = FILE_NOT_RECOGNIZED;
        break;

    default:
    {
        const char *ext = tcc_fileextension(filename);
        if (!strcmp(ext, ".tbd"))
            goto case_dyn_or_tbd;
        if (!strcmp(ext, ".dylib")) {
            obj_type = AFF_BINTYPE_DYN;
            goto case_dyn_or_tbd;
        }
        ret = FILE_NOT_RECOGNIZED;
        break;
    }

#elif defined TCC_TARGET_PE
    default:
        if (pe_load_file(s1, fd, filename))
            ret = FILE_NOT_RECOGNIZED;
        break;
#endif

#ifdef TCC_TARGET_COFF
    case AFF_BINTYPE_C67:
        ret = tcc_load_coff(s1, fd);
        break;
#endif
    }

    close(fd);
    s1->current_filename = saved_filename;
    if (ret == FILE_NOT_RECOGNIZED)
        return tcc_error_noabort("%s: unrecognized file type", filename);
    return ret;
}

/* OpenBSD: choose latest from libxxx.so.x.y versions */
#if defined TARGETOS_OpenBSD && !defined _WIN32
#include <glob.h>
static int tcc_glob_so(TCCState *s1, const char *pattern, char *buf, int size)
{
    const char *star;
    glob_t g;
    char *p;
    int i, v, v1, v2, v3;

    star = strchr(pattern, '*');
    if (!star || glob(pattern, 0, NULL, &g))
        return -1;
    for (v = -1, i = 0; i < g.gl_pathc; ++i) {
        p = g.gl_pathv[i];
        if (2 != sscanf(p + (star - pattern), "%d.%d.%d", &v1, &v2, &v3))
            continue;
        if ((v1 = v1 * 1000 + v2) > v)
            v = v1, pstrcpy(buf, size, p);
    }
    globfree(&g);
    return v;
}
#endif

static int guess_filetype(const char *filename)
{
    int filetype = 0;
    if (1) {
        /* use a file extension to detect a filetype */
        const char *ext = tcc_fileextension(filename);
        if (ext[0]) {
            ext++;
            if (!strcmp(ext, "S"))
                filetype = AFF_TYPE_ASMPP;
            else if (!strcmp(ext, "s"))
                filetype = AFF_TYPE_ASM;
            else if (!PATHCMP(ext, "c")
                     || !PATHCMP(ext, "h")
                     || !PATHCMP(ext, "i"))
                filetype = AFF_TYPE_C;
            else
                filetype |= AFF_TYPE_BIN;
        } else {
            filetype = AFF_TYPE_C;
        }
    }
    return filetype;
}

ST_FUNC int tcc_add_file_internal(TCCState *s1, const char *filename, int flags)
{
    int fd;

#if defined TARGETOS_OpenBSD && !defined _WIN32
    char buf[1024];
    if (tcc_glob_so(s1, filename, buf, sizeof buf) >= 0)
        filename = buf;
#endif

    if (0 == (flags & AFF_TYPE_MASK))
        flags |= guess_filetype(filename);

    /* ignore binary files with -E */
    if (s1->output_type == TCC_OUTPUT_PREPROCESS
        && (flags & AFF_TYPE_BIN))
        return 0;

    /* open the file */
    fd = _tcc_open(s1, filename);
    if (fd < 0) {
        if (flags & AFF_PRINT_ERROR)
            tcc_error_noabort("file '%s' not found", filename);
        return FILE_NOT_FOUND;
    }

    if (flags & AFF_TYPE_BIN)
        return tcc_add_binary(s1, flags, filename, fd);

    dynarray_add(&s1->target_deps, &s1->nb_target_deps, tcc_strdup(filename));
    return tcc_compile(s1, flags, filename, fd);
}

LIBTCCAPI int tcc_add_file(TCCState *s, const char *filename)
{
#ifdef TINYC_HAVE_URL
    TCCState *s1 = s; /* for tcc_error_noabort */
    const char *local = filename;
    const char *key_seed = NULL;
    if (tinyc_url_is_url(filename)) {
        TinycUrlCtx *ctx = url_ctx_of(s);
        char dir[4096], parent[4096];
        const char *slash;
        local = tinyc_url_fetch_file(ctx, filename);
        if (!local) {
            tcc_error_noabort("%s", tinyc_url_last_error());
            return -1;
        }
        key_seed = filename;
        /* a fetched file's quoted includes may resolve against
         * the directory the file was fetched from */
        url_dirname(local, dir, sizeof dir);
        slash = strrchr(filename, '/');
        if (slash && slash > filename) {
            size_t n = (size_t)(slash - filename);
            if (n >= sizeof parent) n = sizeof parent - 1;
            memcpy(parent, filename, n);
            parent[n] = 0;
            tinyc_url_ctx_add_origin(ctx, dir, parent);
        }
    }
    if (tinyc_url_is_zip_file(local))
        return url_add_package(s, local, key_seed);
    if (guess_filetype(local) & (AFF_TYPE_C | AFF_TYPE_ASMPP))
        url_prefetch(s, local, NULL);
    return tcc_add_file_internal(s, local, s->filetype | AFF_PRINT_ERROR);
#else
    return tcc_add_file_internal(s, filename, s->filetype | AFF_PRINT_ERROR);
#endif
}

/* A library search must not stop at a shared object built for a
   different machine: GNU ld skips such a file ("skipping
   incompatible") and keeps searching, while tcc_load_dll reports
   "bad architecture" as a hard error, which aborts the search
   before later directories are tried. The distinction matters
   whenever a search directory holds another architecture's
   libraries ahead of the target's own: on an Android device the
   baked library path lists the device's own /system/lib64 before
   the sysroot the embedder registers, so linking for the other
   Android architecture died in tcc_add_runtime on the device libc
   without ever trying the sysroot copy (and the matching
   architecture silently linked the device libc instead of the
   sysroot one). Peek at the candidate with the same test
   tcc_load_dll applies and treat a foreign-architecture shared
   object as not found here. A file named explicitly (tcc_add_file)
   does not go through this search and keeps the hard error. */
static int lib_candidate_wrong_arch(TCCState *s1, const char *filename)
{
    ElfW(Ehdr) ehdr;
    int fd, ret = 0;

    fd = _tcc_open(s1, filename);
    if (fd < 0)
        return 0;
    if (tcc_object_type(fd, &ehdr) == AFF_BINTYPE_DYN
        && (ehdr.e_ident[5] != ELFDATA2LSB
            || ehdr.e_machine != EM_TCC_TARGET))
        ret = 1;
    close(fd);
    return ret;
}

static int tcc_add_library_internal(TCCState *s1, const char *fmt,
    const char *filename, int flags, char **paths, int nb_paths)
{
    char buf[1024];
    int i, ret;

    for(i = 0; i < nb_paths; i++) {
        snprintf(buf, sizeof(buf), fmt, paths[i], filename);
        if (lib_candidate_wrong_arch(s1, buf))
            continue;
#ifdef TINYC_HAVE_URL
        /* a name missing from a network-backed directory is
         * fetched from that directory's URL first, so -l and the
         * other by-name lookups resolve over the network with the
         * same directory order as local ones */
        if (s1->url_ctx && fmt[0] == '%' && fmt[1] == 's' && fmt[2] == '/' &&
            !url_path_exists(buf)) {
            const char *base = tinyc_url_ctx_dir_url(
                (TinycUrlCtx *)s1->url_ctx, paths[i]);
            if (base) {
                size_t dl = strlen(paths[i]);
                if (strncmp(buf, paths[i], dl) == 0 && buf[dl] == '/')
                    url_try_fetch((TinycUrlCtx *)s1->url_ctx, base,
                                  paths[i], buf + dl + 1, buf, sizeof buf);
            }
        }
#endif
        ret = tcc_add_file_internal(s1, buf, flags & ~AFF_PRINT_ERROR);
        if (ret != FILE_NOT_FOUND)
            return ret;
    }
    if (flags & AFF_PRINT_ERROR)
        tcc_error_noabort("%s '%s' not found",
            flags & AFF_TYPE_LIB ? "library" : "file", filename);
    return FILE_NOT_FOUND;
}

/* find and load a dll. Return non zero if not found */
ST_FUNC int tcc_add_dll(TCCState *s, const char *filename, int flags)
{
    return tcc_add_library_internal(s, "%s/%s", filename, flags,
        s->library_paths, s->nb_library_paths);
}

/* find [cross-]libtcc1.a and tcc helper objects in library path */
ST_FUNC int tcc_add_support(TCCState *s1, const char *filename)
{
    char buf[100];
    if (CONFIG_TCC_CROSSPREFIX[0])
        filename = strcat(strcpy(buf, CONFIG_TCC_CROSSPREFIX), filename);
    return tcc_add_dll(s1, filename, AFF_PRINT_ERROR);
}

#ifdef TCC_TARGET_UNIX
ST_FUNC int tcc_add_crt(TCCState *s1, const char *filename)
{
    return tcc_add_library_internal(s1, "%s/%s",
        filename, AFF_PRINT_ERROR, s1->crt_paths, s1->nb_crt_paths);
}
#endif

/* the library name is the same as the argument of the '-l' option */
LIBTCCAPI int tcc_add_library(TCCState *s, const char *libraryname)
{
    static const char * const libs[] = {
#if defined TCC_TARGET_PE
        "%s/%s.def", "%s/lib%s.def", "%s/%s.dll", "%s/lib%s.dll",
#elif defined TCC_TARGET_MACHO
        "%s/lib%s.dylib", "%s/lib%s.tbd",
#elif defined TARGETOS_OpenBSD
        "%s/lib%s.so.*",
#else
        "%s/lib%s.so",
#endif
        "%s/lib%s.a",
        NULL
    };
    int flags = AFF_TYPE_LIB | (s->filetype & AFF_WHOLE_ARCHIVE);
    /* if libraryname begins with a colon, it means search lib paths for
       exactly the following file, without lib prefix or anything */
    if (*libraryname == ':') {
        libraryname++;
    } else {
        /* Search directory-major, not form-major: for each library
           directory in order, try the file forms in order
           (.dylib/.tbd/.a on Mach-O, .so/.a elsewhere). Form-major
           let a stub in a later directory shadow the real library
           in an earlier one: on macOS the SDK's libcurl.tbd beat
           the bundled libcurl.a, so -lcurl silently linked the
           system libcurl instead of the bundled one (and the
           bundled ws handler was never in the binary at all).
           Directory-major is also what GNU ld does. */
        int i;
        for (i = 0; i < s->nb_library_paths; i++) {
            const char * const *pp = libs;
            if (s->static_link)
                pp += sizeof(libs) / sizeof(*libs) - 2; /* only "%s/lib%s.a" */
            while (*pp) {
                int ret = tcc_add_library_internal(s, *pp,
                    libraryname, flags, s->library_paths + i, 1);
                if (ret != FILE_NOT_FOUND)
                    return ret;
                ++pp;
            }
        }
    }
    /* fallback to try file without pre- or sufffix */
    return tcc_add_dll(s, libraryname, flags | AFF_PRINT_ERROR);
}

/* handle #pragma comment(lib,) */
ST_FUNC void tcc_add_pragma_libs(TCCState *s1)
{
    int i;
    for (i = 0; i < s1->nb_pragma_libs; i++)
        tcc_add_library(s1, s1->pragma_libs[i]);
}

/********************************************************/
/* options parser */

static int strstart(const char *val, const char **str)
{
    const char *p, *q;
    p = *str;
    q = val;
    while (*q) {
        if (*p != *q)
            return 0;
        p++;
        q++;
    }
    *str = p;
    return 1;
}

struct lopt {
    TCCState *s;
    const char *opt, *arg;
    int match;
};

/* match linker option */
static int link_option(struct lopt *o, const char *q)
{
    const char *p;
    int c, r;
redo:
    /* there should be 1 or 2 dashes */
    p = o->opt;
    if (*p++ != '-')
        return 0;
    if (*p == '-')
        p++;
    r = 1;
    if (q[0] == '?') { /* check for no-/disable- prefix */
        ++q;
        if (p[0] == 'n' && p[1] == 'o' && p[2] == '-')
            p += 3, r = -1;
#ifdef TCC_TARGET_PE
        else if (0 == memcmp(p, "disable-", 8))
            p += 8, r = -1;
#endif
    }
    while ((c = *q) == *p) {
        if (c == '\0')
            goto succ; /* -Wl,-opt */
        ++p;
        if (c == '=')
            goto succ; /* -Wl,-opt=arg */
        ++q;
    }
    if (*p == '\0') {
        if (c == '|')
            goto succ;
        if (c == '=' || c == ':') {
            if (o->s->link_optind + 1 < o->s->link_argc) {
                p = o->s->link_argv[++o->s->link_optind];
                goto succ; /* -Wl,-opt,arg */
            }
            o->match = 1; /* -Wl,-opt -Wl,arg */
            return 0;
        }
    } else if (c == ':')
        goto succ; /* -Wl,-Iarg */
    while (*q)
        if (*q++ == '|')
            goto redo;
    return 0;
succ:
    o->arg = p;
    //printf("set %s '%s'\n", o->opt, o->arg);
    return r;
}

static void args_parser_add_file(TCCState *s, const char* filename, int filetype);

#define SET_OR_CLEAR(v,f) (v = r > 0 ? v | f : v & ~f)
#define SET_OR_CLEAR_2(v,f1,f2) (v = r > 0 ? v | f1 : v & ~f2)

/* Parse a stack size in bytes (see the stack= and -z stack-size=
   branches in tcc_set_linker): a positive multiple of 16, at most
   1 GiB.  On success the value is stored in s1->stack_size; on
   failure a named error is reported and -1 returned.  The
   parameter is named s1 because tcc_error_noabort expands to a
   state-entering call on s1. */
static int tcc_parse_stack_size(TCCState *s1, const char *arg)
{
    char *end;
    unsigned long v;
    if (!arg || !*arg)
        return tcc_error_noabort("stack size is missing");
    v = strtoul(arg, &end, 10);
    if (end == arg || *end)
        return tcc_error_noabort("invalid stack size '%s'", arg);
    if (v == 0 || (v & 15) || v > 0x40000000)
        return tcc_error_noabort("stack size '%s' out of range: "
            "a positive multiple of 16, at most 1073741824", arg);
    s1->stack_size = (unsigned)v;
    return 0;
}

/* set linker options */
static int tcc_set_linker(TCCState *s, const char *optarg)
{
    TCCState *s1 = s;

    dynarray_split(&s1->link_argv, &s1->link_argc, optarg, ',');

    while (s->link_optind < s->link_argc) {
        char *end = NULL;
        int ignoring = 0;
        struct lopt o = {0};
        int r;
        o.s = s;
        o.opt = s->link_argv[s->link_optind];

        if (link_option(&o, "Bsymbolic")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-Bsymbolic is not supported "
                "for a cpu-only (none) target: symbolic binding is "
                "recorded in a dynamic section; a flat image has no "
                "dynamic section");
#else
            s->symbolic = 1;
#endif
        } else if (link_option(&o, "nostdlib")) {
            s->nostdlib_paths = 1;
        } else if (link_option(&o, "e=|entry=")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-e is not supported for a "
                "cpu-only (none) target: the entry point of a flat "
                "image is its base address, fixed by the loading "
                "contract; there is no header to hold an entry symbol");
#else
            tcc_set_str(&s->elf_entryname, o.arg);
#endif
        } else if (link_option(&o, "image-base=|Ttext=")) {
            s->text_addr = strtoull(o.arg, &end, 16);
            s->has_text_addr = 1;
        } else if (link_option(&o, "init=")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-init is not supported "
                "for a cpu-only (none) target: no loader or crt runs "
                "an init function for a flat image; the start shim "
                "calls the user entry and nothing else");
#else
            tcc_set_str(&s->init_symbol, o.arg);
            ignoring = 1;
#endif
        } else if (link_option(&o, "fini=")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-fini is not supported "
                "for a cpu-only (none) target: no loader or crt runs "
                "a fini function for a flat image; the start shim "
                "calls the user entry and nothing else");
#else
            tcc_set_str(&s->fini_symbol, o.arg);
            ignoring = 1;
#endif
        } else if (link_option(&o, "Map=")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-Map is not supported for "
                "a cpu-only (none) target: no link map is produced "
                "for a flat image");
#else
            tcc_set_str(&s->mapfile, o.arg);
            ignoring = 1;
#endif
        } else if (link_option(&o, "oformat=")) {
#ifdef TARGETOS_NONE
            /* a cpu-only target has exactly one output format:
               the flat binary image */
            if (0==strcmp("binary", o.arg))
                s->output_format = TCC_OUTPUT_FORMAT_BINARY;
            else
                return tcc_error_noabort("output format '%s' is not "
                    "available for a cpu-only (none) target: its only "
                    "output format is a flat binary image", o.arg);
#else
#if defined TCC_TARGET_PE
            if (0 == strncmp("pe-", o.arg, 3))
#elif PTR_SIZE == 8
            if (0 == strncmp("elf64-", o.arg, 6))
#else
            if (0 == strncmp("elf32-", o.arg, 6))
#endif
                s->output_format = TCC_OUTPUT_FORMAT_ELF;
            else if (0==strcmp("binary", o.arg))
                s->output_format = TCC_OUTPUT_FORMAT_BINARY;
#if defined TCC_TARGET_COFF
            else if (0==strcmp("coff", o.arg))
                s->output_format = TCC_OUTPUT_FORMAT_COFF;
#endif
            else
                goto err;
#endif
        } else if (link_option(&o, "export-all-symbols|export-dynamic|E")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,%s is not supported for a "
                "cpu-only (none) target: it exports symbols through "
                "a dynamic symbol table; a flat image has no dynamic "
                "symbol table", o.opt);
#else
            s->rdynamic = 1;
#endif
        } else if (link_option(&o, "rpath=")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-rpath is not supported "
                "for a cpu-only (none) target: a runtime library "
                "search path is stored in a dynamic section "
                "(DT_RPATH); a flat image has no dynamic section and "
                "no runtime library search");
#else
            tcc_concat_str(&s->rpath, o.arg, ':');
#endif
        } else if (link_option(&o, "dynamic-linker=|I:")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-dynamic-linker is not "
                "supported for a cpu-only (none) target: it names "
                "an ELF interpreter for the program headers; a flat "
                "image has no program headers and no interpreter");
#else
            tcc_set_str(&s->elfint, o.arg);
#endif
        } else if (link_option(&o, "enable-new-dtags")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-enable-new-dtags is not "
                "supported for a cpu-only (none) target: it selects "
                "between DT_RPATH and DT_RUNPATH in a dynamic "
                "section; a flat image has no dynamic section");
#else
            s->enable_new_dtags = 1;
#endif
        } else if (link_option(&o, "section-alignment=")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-section-alignment is "
                "not supported for a cpu-only (none) target: it "
                "sets the alignment of ELF segments; a flat image "
                "has no segments - its sections are packed at their "
                "own alignments by the flat layout");
#else
            s->section_align = strtoul(o.arg, &end, 16);
#endif
        } else if (link_option(&o, "soname=|install_name=")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-soname is not supported "
                "for a cpu-only (none) target: a soname is stored "
                "in a shared library's dynamic section; a flat "
                "image has no dynamic section and is never loaded "
                "by name");
#else
            tcc_set_str(&s->soname, o.arg);
#endif
        } else if (!!(r = link_option(&o, "?whole-archive"))) {
            SET_OR_CLEAR(s->filetype, AFF_WHOLE_ARCHIVE);
        } else if (link_option(&o, "znodelete")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-znodelete is not "
                "supported for a cpu-only (none) target: it sets a "
                "flag in a dynamic section; a flat image has no "
                "dynamic section");
#else
            s->znodelete = 1;
#endif
#ifdef TCC_TARGET_PE
        } else if (link_option(&o, "large-address-aware")) {
            s->pe_characteristics |= 0x20;
        } else if (!!(r = link_option(&o, "?dynamicbase"))) {
            SET_OR_CLEAR_2(s1->pe_dll_characteristics, 0x40, 0x60);
        } else if (!!(r = link_option(&o, "?high-entropy-va"))) {
            SET_OR_CLEAR_2(s1->pe_dll_characteristics, 0x60, 0x20);
        } else if (!!(r = link_option(&o, "?nxcompat"))) {
            SET_OR_CLEAR(s1->pe_dll_characteristics, 0x100);
        } else if (!!(r = link_option(&o, "?tsaware"))) {
            SET_OR_CLEAR(s1->pe_dll_characteristics, 0x8000);
        } else if (link_option(&o, "file-alignment=")) {
            s->pe_file_align = strtoul(o.arg, &end, 16);
        } else if (link_option(&o, "stack=")) {
            if (tcc_parse_stack_size(s, o.arg) < 0)
                return -1;
            s->pe_stack_size = s->stack_size;
        } else if (link_option(&o, "subsystem=")) {
            if (pe_setsubsy(s, o.arg) < 0)
                goto err;
#elif defined TCC_TARGET_MACHO
        } else if (link_option(&o, "all_load")) {
	    s->filetype |= AFF_WHOLE_ARCHIVE;
        } else if (link_option(&o, "force_load=")) {
            args_parser_add_file(s, o.arg, AFF_TYPE_LIB | AFF_WHOLE_ARCHIVE);
        } else if (link_option(&o, "single_module")) {
            ignoring = 1;
#endif
        } else if (link_option(&o, "stack=|stack-size=")) {
#ifdef TARGETOS_NONE
            /* a cpu-only target has no stack size to set: the
               stack is provided by the loader under the flat
               loading contract, and a flat image has no header
               field to record a requested size in */
            return tcc_error_noabort("-Wl,%s is not supported for "
                "a cpu-only (none) target: the stack is provided "
                "by the loader under the flat loading contract; a "
                "flat image has no header field to record a stack "
                "size in", o.opt);
#else
            /* the stack size is a generic link option, spelled
               and validated the same on every target; on PE the
               stack= form is the PE branch above, which validates
               through the same parser and copies into
               pe_stack_size exactly as here */
            if (tcc_parse_stack_size(s, o.arg) < 0)
                return -1;
#ifdef TCC_TARGET_PE
            s->pe_stack_size = s->stack_size;
#endif
#endif
        } else if (link_option(&o, "as-needed")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-as-needed is not "
                "supported for a cpu-only (none) target: it prunes "
                "unneeded dynamic dependencies; a flat image has "
                "no dynamic dependencies");
#else
            ignoring = 1;
#endif
        } else if (link_option(&o, "O")) {
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-Wl,-O is not supported for "
                "a cpu-only (none) target: it is an optimization "
                "hint for ELF linking; the flat link performs no "
                "such optimization");
#else
            ignoring = 1;
#endif
        } else if (link_option(&o, "z=")) {
#ifdef TARGETOS_NONE
            /* every -z keyword qualifies dynamic linking or the
               ELF program headers; a flat image has neither.  The
               stack-size keyword is the stack parameter above in
               its GNU spelling and is refused with its own reason. */
            if (0 == strncmp(o.arg, "stack-size=", 11))
                return tcc_error_noabort("-Wl,-z,stack-size is not "
                    "supported for a cpu-only (none) target: the "
                    "stack is provided by the loader under the flat "
                    "loading contract; a flat image has no header "
                    "field to record a stack size in");
            return tcc_error_noabort("-Wl,-z,%s is not supported "
                "for a cpu-only (none) target: -z options qualify "
                "dynamic linking and ELF program headers; a flat "
                "image has neither", o.arg);
#else
            /* -Wl,-z,stack-size=<bytes>: the GNU ld spelling
               arrives with the whole "stack-size=<bytes>" as
               the argument of -z */
            if (0 == strncmp(o.arg, "stack-size=", 11)) {
                if (tcc_parse_stack_size(s, o.arg + 11) < 0)
                    return -1;
#ifdef TCC_TARGET_PE
                s->pe_stack_size = s->stack_size;
#endif
            } else
                ignoring = 1;
#endif
        } else if (link_option(&o, "L:")) {
            tcc_add_library_path(s, o.arg);
        } else if (link_option(&o, "l:")) {
            args_parser_add_file(s, o.arg, AFF_TYPE_LIB | (s->filetype & ~AFF_TYPE_MASK));
        } else if (o.match) {
            return 0; /* expecting argument with next '-Wl,' */
        } else {
    err:
            return tcc_error_noabort("unsupported linker option '%s'", o.opt);
        }
        if (ignoring)
            tcc_warning_c(warn_unsupported)("unsupported linker option '%s'", o.opt);
        ++s->link_optind;
    }
    return 0;
}

typedef struct TCCOption {
    const char *name;
    uint16_t index;
    uint16_t flags;
} TCCOption;

enum {
    TCC_OPTION_ignored = 0,
    TCC_OPTION_HELP,
    TCC_OPTION_HELP2,
    TCC_OPTION_v,
    TCC_OPTION_I,
    TCC_OPTION_D,
    TCC_OPTION_U,
    TCC_OPTION_P,
    TCC_OPTION_L,
    TCC_OPTION_B,
    TCC_OPTION_l,
    TCC_OPTION_bench,
    TCC_OPTION_bt,
    TCC_OPTION_b,
    TCC_OPTION_g,
    TCC_OPTION_c,
    TCC_OPTION_dumpmachine,
    TCC_OPTION_dumpversion,
    TCC_OPTION_d,
    TCC_OPTION_static,
    TCC_OPTION_std,
    TCC_OPTION_shared,
    TCC_OPTION_soname,
    TCC_OPTION_o,
    TCC_OPTION_r,
    TCC_OPTION_Wl,
    TCC_OPTION_Wp,
    TCC_OPTION_W,
    TCC_OPTION_O,
    TCC_OPTION_mfloat_abi,
    TCC_OPTION_march,
    TCC_OPTION_m,
    TCC_OPTION_f,
    TCC_OPTION_isystem,
    TCC_OPTION_iwithprefix,
    TCC_OPTION_include,
    TCC_OPTION_nostdinc,
    TCC_OPTION_nostdlib,
    TCC_OPTION_print_search_dirs,
    TCC_OPTION_rdynamic,
    TCC_OPTION_pthread,
    TCC_OPTION_run,
    TCC_OPTION_rstdin,
    TCC_OPTION_w,
    TCC_OPTION_E,
    TCC_OPTION_M,
    TCC_OPTION_MD,
    TCC_OPTION_MF,
    TCC_OPTION_MM,
    TCC_OPTION_MMD,
    TCC_OPTION_MP,
    TCC_OPTION_x,
    TCC_OPTION_ar,
    TCC_OPTION_impdef,
    /* macho */
    TCC_OPTION_dynamiclib,
    TCC_OPTION_flat_namespace,
    TCC_OPTION_two_levelnamespace,
    TCC_OPTION_undefined,
    TCC_OPTION_install_name,
    TCC_OPTION_compatibility_version ,
    TCC_OPTION_current_version,
};

#define TCC_OPTION_HAS_ARG 0x0001
#define TCC_OPTION_NOSEP   0x0002 /* cannot have space before option and arg */

static const TCCOption tcc_options[] = {
    { "h", TCC_OPTION_HELP, 0 },
    { "-help", TCC_OPTION_HELP, 0 },
    { "?", TCC_OPTION_HELP, 0 },
    { "hh", TCC_OPTION_HELP2, 0 },
    { "v", TCC_OPTION_v, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "-version", TCC_OPTION_v, 0 }, /* handle as verbose, also prints version*/
    { "I", TCC_OPTION_I, TCC_OPTION_HAS_ARG },
    { "D", TCC_OPTION_D, TCC_OPTION_HAS_ARG },
    { "U", TCC_OPTION_U, TCC_OPTION_HAS_ARG },
    { "P", TCC_OPTION_P, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "L", TCC_OPTION_L, TCC_OPTION_HAS_ARG },
    { "B", TCC_OPTION_B, TCC_OPTION_HAS_ARG },
    { "l", TCC_OPTION_l, TCC_OPTION_HAS_ARG },
    { "bench", TCC_OPTION_bench, 0 },
#ifdef CONFIG_TCC_BACKTRACE
    { "bt", TCC_OPTION_bt, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
#endif
#ifdef CONFIG_TCC_BCHECK
    { "b", TCC_OPTION_b, 0 },
#endif
    { "g", TCC_OPTION_g, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
#ifdef TCC_TARGET_MACHO
    { "compatibility_version", TCC_OPTION_compatibility_version, TCC_OPTION_HAS_ARG },
    { "current_version", TCC_OPTION_current_version, TCC_OPTION_HAS_ARG },
    { "dynamiclib", TCC_OPTION_dynamiclib, 0 },
    { "flat_namespace", TCC_OPTION_flat_namespace, 0 },
    { "install_name", TCC_OPTION_install_name, TCC_OPTION_HAS_ARG },
    { "two_levelnamespace", TCC_OPTION_two_levelnamespace, 0 },
    { "undefined", TCC_OPTION_undefined, TCC_OPTION_HAS_ARG },
#endif
    { "c", TCC_OPTION_c, 0 },
    { "dumpmachine", TCC_OPTION_dumpmachine, 0},
    { "dumpversion", TCC_OPTION_dumpversion, 0},
    { "d", TCC_OPTION_d, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "static", TCC_OPTION_static, 0 },
    { "std", TCC_OPTION_std, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "shared", TCC_OPTION_shared, 0 },
    { "soname", TCC_OPTION_soname, TCC_OPTION_HAS_ARG },
    { "o", TCC_OPTION_o, TCC_OPTION_HAS_ARG },
    { "pthread", TCC_OPTION_pthread, 0},
    { "run", TCC_OPTION_run, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "rstdin", TCC_OPTION_rstdin, TCC_OPTION_HAS_ARG },
    { "rdynamic", TCC_OPTION_rdynamic, 0 },
    { "r", TCC_OPTION_r, 0 },
    { "Wl,", TCC_OPTION_Wl, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "Wp,", TCC_OPTION_Wp, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "W", TCC_OPTION_W, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "O", TCC_OPTION_O, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
#ifdef TCC_TARGET_ARM
    { "mfloat-abi", TCC_OPTION_mfloat_abi, TCC_OPTION_HAS_ARG },
#endif
    { "march", TCC_OPTION_march, TCC_OPTION_HAS_ARG },
    { "m", TCC_OPTION_m, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "f", TCC_OPTION_f, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "isystem", TCC_OPTION_isystem, TCC_OPTION_HAS_ARG },
    { "include", TCC_OPTION_include, TCC_OPTION_HAS_ARG },
    { "nostdinc", TCC_OPTION_nostdinc, 0 },
    { "nostdlib", TCC_OPTION_nostdlib, 0 },
    { "print-search-dirs", TCC_OPTION_print_search_dirs, 0 },
    { "w", TCC_OPTION_w, 0 },
    { "E", TCC_OPTION_E, 0},
    { "M", TCC_OPTION_M, 0},
    { "MM", TCC_OPTION_MM, 0},
    { "MD", TCC_OPTION_MD, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "MMD", TCC_OPTION_MMD, TCC_OPTION_HAS_ARG | TCC_OPTION_NOSEP },
    { "MF", TCC_OPTION_MF, TCC_OPTION_HAS_ARG },
    { "MP", TCC_OPTION_MP, 0},
    { "x", TCC_OPTION_x, TCC_OPTION_HAS_ARG },
    /* tcctools */
    { "ar", TCC_OPTION_ar, 0},
#ifdef TCC_TARGET_PE
    { "impdef", TCC_OPTION_impdef, 0},
#endif
    /* ignored (silently, except after -Wunsupported) */
    { "arch", 0, TCC_OPTION_HAS_ARG},
    { "C", 0, 0 },
    { "-param", 0, TCC_OPTION_HAS_ARG },
    { "pedantic", 0, 0 },
    { "pie", 0, 0 },
    { "no-pie", 0, 0 },
    { "pipe", 0, 0 },
    { "s", 0, 0 },
    { "traditional", 0, 0 },
    { NULL, 0, 0 },
};

typedef struct FlagDef {
    uint16_t offset;
    uint16_t flags;
    const char *name;
} FlagDef;

#define WD_ALL    0x0001 /* warning is activated when using -Wall */
#define FD_INVERT 0x0002 /* invert value before storing */

static const FlagDef options_W[] = {
    { offsetof(TCCState, warn_all), WD_ALL, "all" },
    { offsetof(TCCState, warn_error), 0, "error" },
    { offsetof(TCCState, warn_write_strings), 0, "write-strings" },
    { offsetof(TCCState, warn_unsupported), 0, "unsupported" },
    { offsetof(TCCState, warn_implicit_function_declaration), WD_ALL, "implicit-function-declaration" },
    { offsetof(TCCState, warn_discarded_qualifiers), WD_ALL, "discarded-qualifiers" },
    { offsetof(TCCState, warn_null_to_nonoptional), 0, "null-to-nonoptional" },
    { 0, 0, NULL }
};

static const FlagDef options_f[] = {
    { offsetof(TCCState, char_is_unsigned), 0, "unsigned-char" },
    { offsetof(TCCState, char_is_unsigned), FD_INVERT, "signed-char" },
    { offsetof(TCCState, nocommon), FD_INVERT, "common" },
    { offsetof(TCCState, leading_underscore), 0, "leading-underscore" },
    { offsetof(TCCState, ms_extensions), 0, "ms-extensions" },
    { offsetof(TCCState, dollars_in_identifiers), 0, "dollars-in-identifiers" },
    { offsetof(TCCState, test_coverage), 0, "test-coverage" },
    { offsetof(TCCState, reverse_funcargs), 0, "reverse-funcargs" },
    { offsetof(TCCState, gnu89_inline), 0, "gnu89-inline" },
    { offsetof(TCCState, unwind_tables), 0, "asynchronous-unwind-tables" },
    { 0, 0, NULL }
};

static const FlagDef options_m[] = {
    { offsetof(TCCState, ms_bitfields), 0, "ms-bitfields" },
#ifdef TCC_TARGET_X86_64
    { offsetof(TCCState, nosse), FD_INVERT, "sse" },
#endif
    { 0, 0, NULL }
};

static int set_flag(TCCState *s, const FlagDef *flags, const char *name)
{
    int value, mask, ret;
    const FlagDef *p;
    const char *r;
    unsigned char *f;

    r = name, value = !strstart("no-", &r), mask = 0;

    /* when called with options_W, look for -W[no-]error=<option> */
    if ((flags->flags & WD_ALL) && strstart("error=", &r))
        value = value ? WARN_ON|WARN_ERR : WARN_NOE, mask = WARN_ON;

    for (ret = -1, p = flags; p->name; ++p) {
        if (ret) {
            if (strcmp(r, p->name))
                continue;
        } else {
            if (0 == (p->flags & WD_ALL))
                continue;
        }

        f = (unsigned char *)s + p->offset;
        *f = (*f & mask) | (value ^ !!(p->flags & FD_INVERT));

        if (ret) {
            ret = 0;
            if (strcmp(r, "all"))
                break;
        }
    }
    return ret;
}

static const char dumpmachine_str[] =
/* this is a best guess, please refine as necessary */
#ifdef TCC_TARGET_I386
    "i386-pc"
#elif defined TCC_TARGET_X86_64
    "x86_64-pc"
#elif defined TCC_TARGET_C67
    "c67"
#elif defined TCC_TARGET_ARM
    "arm"
#elif defined TCC_TARGET_ARM64
    "aarch64"
#elif defined TCC_TARGET_RISCV64
    "riscv64"
#endif
    "-"
#ifdef TCC_TARGET_PE
    "mingw32"
#elif defined(TCC_TARGET_MACHO)
    "apple-darwin"
#elif TARGETOS_FreeBSD || TARGETOS_FreeBSD_kernel
    "freebsd"
#elif TARGETOS_OpenBSD
    "openbsd"
#elif TARGETOS_NetBSD
    "netbsd"
#elif CONFIG_TCC_MUSL
    "linux-musl"
#else
    "linux-gnu"
#endif
;

#if defined TCC_TARGET_MACHO
static uint32_t parse_version(TCCState *s1, const char *version)
{
    uint32_t a = 0;
    uint32_t b = 0;
    uint32_t c = 0;
    char* last;

    a = strtoul(version, &last, 10);
    if (*last == '.') {
        b = strtoul(&last[1], &last, 10);
        if (*last == '.')
             c = strtoul(&last[1], &last, 10);
    }
    if (*last || a > 0xffff || b > 0xff || c > 0xff)
        tcc_error_noabort("version a.b.c not correct: %s", version);
    return (a << 16) | (b << 8) | c;
}
#endif

/* insert args from 'p' (separated by sep or ' ') into argv at position 'optind' */
static void insert_args(TCCState *s1, char ***pargv, int *pargc, int optind, const char *p, int sep)
{
    int argc = 0;
    char **argv = NULL;
    int i;
    for (i = 0; i < *pargc; ++i)
        if (i == optind)
            dynarray_split(&argv, &argc, p, sep);
        else
            dynarray_add(&argv, &argc, tcc_strdup((*pargv)[i]));
    dynarray_reset(&s1->argv, &s1->argc);
    *pargc = s1->argc = argc;
    *pargv = s1->argv = argv;
}

static void args_parser_add_file(TCCState *s, const char* filename, int filetype)
{
    struct filespec *f = tcc_malloc(sizeof *f + strlen(filename));
    f->type = filetype;
    strcpy(f->name, filename);
    dynarray_add(&s->files, &s->nb_files, f);
    if (filetype & AFF_TYPE_LIB)
        ++s->nb_libraries;
}

#ifdef TARGETOS_NONE
/* The option table's compatibility entries (index
   TCC_OPTION_ignored) are swallowed silently on hosted targets.
   A cpu-only target refuses them by name instead: each of them
   asks for something a flat compile does not perform, and a
   silently accepted option whose effect never happens is the
   worst outcome for the person who set it.  The reason returned
   here states, per option, what it asks for and why a flat
   target does not do it. */
static const char *tcc_none_ignored_reason(const char *name)
{
    if (0 == strcmp(name, "arch"))
        return "it selects one architecture of a multi-architecture "
            "(universal) binary; each cpu-only compiler builds for "
            "exactly one architecture";
    if (0 == strcmp(name, "C"))
        return "it asks the preprocessor to keep comments in its "
            "output; this compiler's preprocessor does not retain "
            "comments on any target";
    if (0 == strcmp(name, "-param"))
        return "it tunes a gcc --param value; this compiler has no "
            "such tuning parameters on any target";
    if (0 == strcmp(name, "pedantic"))
        return "it requests stricter ISO C diagnostics; this "
            "compiler's diagnostics do not change with it on any "
            "target";
    if (0 == strcmp(name, "pie"))
        return "a position-independent executable is an ELF "
            "loading model; a flat image is linked at a fixed base "
            "and entered there - it has no PIE variant";
    if (0 == strcmp(name, "no-pie"))
        return "a flat image is always linked at a fixed base and "
            "entered there; there is no position-independent "
            "variant for this option to decline";
    if (0 == strcmp(name, "pipe"))
        return "it is a driver hint to use pipes instead of "
            "temporary files; this compiler compiles in memory and "
            "uses no temporary files";
    if (0 == strcmp(name, "s"))
        return "it strips the symbol table from a loadable "
            "output; a flat image is written with no symbol table "
            "- there is nothing to strip";
    if (0 == strcmp(name, "traditional"))
        return "it requests traditional (pre-ANSI) C semantics; "
            "this compiler does not implement them on any target";
    return NULL;
}

/* Two -f flags ask for products a flat target does not have.
   Only the positive form is refused: the "no-" form asks for
   exactly the state a cpu-only target is always in, so its
   request is honored by construction. */
static int tcc_none_check_f_flag(TCCState *s1, const char *optarg)
{
    const char *name = optarg;
    if (strstart("no-", &name))
        return 0;
    if (0 == strcmp(name, "asynchronous-unwind-tables"))
        return tcc_error_noabort("-fasynchronous-unwind-tables is "
            "not supported for a cpu-only (none) target: unwind "
            "tables are metadata for an OS runtime unwinder; a "
            "flat image has no unwinder, and they are never "
            "generated for it");
    if (0 == strcmp(name, "test-coverage"))
        return tcc_error_noabort("-ftest-coverage is not "
            "supported for a cpu-only (none) target: coverage data "
            "is written out by a hosted runtime when the program "
            "exits; a flat image has no such runtime and nowhere "
            "to write it");
    return 0;
}
#endif

/* using * to argc/argv to let "tcc -ar" benefit from @listfile expansion */
PUB_FUNC int tcc_parse_args(TCCState *s, int *pargc, char ***pargv)
{
    TCCState *s1 = s;
    const TCCOption *popt;
    const char *optarg, *r;
    const char *run = NULL;
    int optind = 1, empty = 1, x;
    char **argv = *pargv;
    int argc = *pargc;

    s->link_optind = s->link_argc;

    while (optind < argc) {
        r = argv[optind];
        if (r[0] == '@' && r[1] != '\0') { /* read @listfile */
            int fd; char *p;
            fd = open(++r, O_RDONLY | O_BINARY);
            if (fd < 0)
                return tcc_error_noabort("listfile '%s' not found", r);
            p = tcc_load_text(fd);
            insert_args(s1, &argv, &argc, optind, p, 0);
            close(fd), tcc_free(p);
            continue;
        }
        optind++;
        if (r[0] != '-' || r[1] == '\0') { /* file or '-' (stdin) */
            args_parser_add_file(s, r, s->filetype);
            empty = 0;
        dorun:
            if (run)
                break;
            continue;
        }
        /* Also allow "tcc <files...> -run -- <args...>" */
        if (r[1] == '-' && r[2] == '\0')
            goto dorun;

        /* find option in table */
        for(popt = tcc_options; ; ++popt) {
            const char *p1 = popt->name;
            const char *r1 = r + 1;
            if (p1 == NULL)
                return tcc_error_noabort("invalid option -- '%s'", r);
            if (!strstart(p1, &r1))
                continue;
            optarg = r1;
            if (popt->flags & TCC_OPTION_HAS_ARG) {
                if (*r1 == '\0' && !(popt->flags & TCC_OPTION_NOSEP)) {
                    if (optind >= argc)
                        return tcc_error_noabort("argument to '%s' is missing", r);
                    optarg = argv[optind++];
                }
            } else if (*r1 != '\0')
                continue;
            break;
        }

#ifdef TARGETOS_NONE
        if (popt->index == TCC_OPTION_ignored) {
            const char *reason = tcc_none_ignored_reason(popt->name);
            if (reason)
                return tcc_error_noabort("option '%s' is not "
                    "supported for a cpu-only (none) target: %s",
                    r, reason);
        }
#endif
        switch(popt->index) {
        case TCC_OPTION_I:
            tcc_add_include_path(s, optarg);
            break;
        case TCC_OPTION_D:
            tcc_define_symbol(s, optarg, NULL);
            break;
        case TCC_OPTION_U:
            tcc_undefine_symbol(s, optarg);
            break;
        case TCC_OPTION_L:
            tcc_add_library_path(s, optarg);
            break;
        case TCC_OPTION_B:
            /* set tcc utilities path (mainly for tcc development) */
            tcc_set_lib_path(s, optarg);
            continue;
        case TCC_OPTION_l:
            args_parser_add_file(s, optarg, AFF_TYPE_LIB | (s->filetype & ~AFF_TYPE_MASK));
            break;
        case TCC_OPTION_pthread:
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-pthread is not supported "
                "for a cpu-only (none) target: it links the pthread "
                "library of a hosted C library; a cpu-only target "
                "has no C library and no thread runtime");
#else
            s->option_pthread = 1;
#endif
            break;
        case TCC_OPTION_bench:
            s->do_bench = 1;
            break;
#ifdef CONFIG_TCC_BACKTRACE
        case TCC_OPTION_bt:
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-bt is not supported for a "
                "cpu-only (none) target: backtraces are produced by "
                "a runtime the target does not ship, from debug "
                "information a flat image cannot carry");
#else
            s->rt_num_callers = atoi(optarg); /* zero = default (6) */
            goto enable_backtrace;
#endif
        enable_backtrace:
            s->do_backtrace = 1;
            if (0 == s->do_debug)
                s->do_debug = 1;
	    s->dwarf = CONFIG_DWARF_VERSION;
            break;
#ifdef CONFIG_TCC_BCHECK
        case TCC_OPTION_b:
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-b is not supported for a "
                "cpu-only (none) target: bounds checking is "
                "serviced by a runtime (bcheck.o) that is not part "
                "of this target's libraries");
#else
            s->do_bounds_check = 1;
            goto enable_backtrace;
#endif
#endif
#endif
        case TCC_OPTION_g:
            s->do_debug = 2;
            s->dwarf = CONFIG_DWARF_VERSION;
        g_redo:
            if (strstart("dwarf", &optarg)) {
                s->dwarf = (*optarg) ? (0 - atoi(optarg)) : DEFAULT_DWARF_VERSION;
            } else if (0 == strcmp("stabs", optarg)) {
                s->dwarf = 0;
            } else if (isnum(*optarg)) {
                x = *optarg++ - '0';
                /* -g0 = no info, -g1 = lines/functions only, -g2 = full info */
                s->do_debug = x > 2 ? 2 : x == 0 && s->do_backtrace ? 1 : x;
                goto g_redo;
#ifdef TCC_TARGET_PE
            } else if (0 == strcmp(".pdb", optarg)) {
                s->dwarf = 5, s->do_debug |= 16;
#endif
            }
            break;
        case TCC_OPTION_c:
            x = TCC_OUTPUT_OBJ;
        set_output_type:
            if (s->output_type)
                tcc_warning("-%s: overriding compiler action already specified", popt->name);
            s->output_type = x;
            break;
        case TCC_OPTION_d:
            if (*optarg == 'D')
                s->dflag = 3;
            else if (*optarg == 'M')
                s->dflag = 7;
            else if (*optarg == 't')
                s->dflag = 16;
            else if (isnum(*optarg))
                g_debug |= atoi(optarg);
            else
                goto unsupported_option;
            break;
        case TCC_OPTION_static:
            s->static_link = 1;
            break;
        case TCC_OPTION_std:
            if (strcmp(optarg, "=c11") == 0 || strcmp(optarg, "=gnu11") == 0)
                s->cversion = 201112;
            break;
        case TCC_OPTION_shared:
            x = TCC_OUTPUT_DLL;
            goto set_output_type;
        case TCC_OPTION_soname:
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-soname is not supported "
                "for a cpu-only (none) target: a soname is stored "
                "in a shared library's dynamic section; a flat "
                "image has no dynamic section and is never loaded "
                "by name");
#else
            tcc_set_str(&s->soname, optarg);
#endif
            break;
        case TCC_OPTION_o:
            if (s->outfile) {
                tcc_warning("multiple -o option");
            }
            tcc_set_str(&s->outfile, optarg);
            break;
        case TCC_OPTION_r:
            /* generate a .o merging several output files */
            s->option_r = 1;
            x = TCC_OUTPUT_OBJ;
            goto set_output_type;
        case TCC_OPTION_isystem:
            tcc_add_sysinclude_path(s, optarg);
            break;
        case TCC_OPTION_include:
            cstr_printf(&s->cmdline_incl, "#include \"%s\"\n", optarg);
            break;
        case TCC_OPTION_nostdinc:
            s->nostdinc = 1;
            break;
        case TCC_OPTION_nostdlib:
            s->nostdlib = 1;
            break;
        case TCC_OPTION_run:
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-run is not supported for a "
                "cpu-only (none) target: a flat image runs by its "
                "loading contract - a loader places it at its link "
                "base and enters it - not inside an OS process");
#elif defined TCC_IS_NATIVE
            /* When from script "#!/usr/bin/tcc -run <options>",
               argv[1] is "-run <options>" and argv[2] is <script-name> */
            run = optarg;
            x = TCC_OUTPUT_MEMORY;
            goto set_output_type;
#else
            return tcc_error_noabort("-run is not available in a cross compiler");
#endif
#ifdef TCC_IS_NATIVE
        case TCC_OPTION_rstdin:
            /* custom stdin for run_main */
            s->run_stdin = optarg;
            break;
#endif
        case TCC_OPTION_v:
            do ++s->verbose; while (*optarg++ == 'v');
            continue;
        case TCC_OPTION_f:
#ifdef TARGETOS_NONE
            if (tcc_none_check_f_flag(s, optarg) < 0)
                return -1;
#endif
            if (set_flag(s, options_f, optarg) < 0)
                goto unsupported_option;
            break;
#ifdef TCC_TARGET_ARM
        case TCC_OPTION_mfloat_abi:
            /* tcc doesn't support soft float yet */
            if (!strcmp(optarg, "softfp")) {
                s->float_abi = ARM_SOFTFP_FLOAT;
            } else if (!strcmp(optarg, "hard"))
                s->float_abi = ARM_HARD_FLOAT;
            else
                return tcc_error_noabort("unsupported float abi '%s'", optarg);
            continue;
#endif
        case TCC_OPTION_march:
            if (tcc_parse_march(s, optarg) < 0)
                return -1;
            break;
        case TCC_OPTION_m:
            if (set_flag(s, options_m, optarg) < 0) {
                if (x = atoi(optarg), x != 32 && x != 64)
                    goto unsupported_option;
                if (PTR_SIZE != x/8)
                    return x;
                continue;
            }
            break;
        case TCC_OPTION_W:
            if (optarg[0] && set_flag(s, options_W, optarg) < 0)
                goto unsupported_option;
            break;
        case TCC_OPTION_w:
            s->warn_none = 1;
            break;
        case TCC_OPTION_rdynamic:
#ifdef TARGETOS_NONE
            return tcc_error_noabort("-rdynamic is not supported "
                "for a cpu-only (none) target: it exports symbols "
                "through a dynamic symbol table; a flat image has "
                "no dynamic symbol table and no dynamic loader");
#else
            s->rdynamic = 1;
#endif
            break;
        case TCC_OPTION_Wl:
            if (tcc_set_linker(s, optarg) < 0)
                return -1;
            break;
        case TCC_OPTION_Wp:
            if (argv[0]) /* not with tcc_set_options() */
                insert_args(s, &argv, &argc, --optind, optarg, ',');
            break;
        case TCC_OPTION_E:
            x = TCC_OUTPUT_PREPROCESS;
            goto set_output_type;
        case TCC_OPTION_P:
            s->Pflag = atoi(optarg) + 1;
            break;

        case TCC_OPTION_M:
            s->include_sys_deps = 1;
            // fall through
        case TCC_OPTION_MM:
            s->just_deps = 1;
            s->gen_deps = 1;
            if (!s->deps_outfile)
                tcc_set_str(&s->deps_outfile, "-");
            break;
        case TCC_OPTION_MD:
            s->include_sys_deps = 1;
            // fall through
        case TCC_OPTION_MMD:
            s->gen_deps = 1;
            /* usually, only "-MMD" is used */
            /* but the Linux Kernel uses "-MMD,depfile" */
            if (*optarg != ',')
                break;
            ++optarg;
            // fall through
        case TCC_OPTION_MF:
            tcc_set_str(&s->deps_outfile, optarg);
            break;
        case TCC_OPTION_MP:
            s->gen_phony_deps = 1;
            break;

        case TCC_OPTION_dumpmachine:
            printf("%s\n", dumpmachine_str);
            exit(0);
        case TCC_OPTION_dumpversion:
            printf ("%s\n", TCC_VERSION);
            exit(0);

        case TCC_OPTION_x:
            x = 0;
            if (*optarg == 'c')
                x = AFF_TYPE_C;
            else if (*optarg == 'a')
                x = AFF_TYPE_ASMPP;
            else if (*optarg == 'b')
                x = AFF_TYPE_BIN;
            else if (*optarg == 'n')
                x = AFF_TYPE_NONE;
            else
                tcc_warning("unsupported language '%s'", optarg);
            s->filetype = x | (s->filetype & ~AFF_TYPE_MASK);
            break;
        case TCC_OPTION_O:
            s->optimize = isnum(optarg[0]) ? optarg[0]-'0' : 1 /* -O -Os */;
            break;
#if defined TCC_TARGET_MACHO
        case TCC_OPTION_dynamiclib:
            x = TCC_OUTPUT_DLL;
            goto set_output_type;
        case TCC_OPTION_flat_namespace:
	     break;
        case TCC_OPTION_two_levelnamespace:
	     break;
        case TCC_OPTION_undefined:
	     break;
        case TCC_OPTION_install_name:
	    tcc_set_str(&s->install_name, optarg);
            break;
        case TCC_OPTION_compatibility_version:
	    s->compatibility_version = parse_version(s, optarg);
            break;
        case TCC_OPTION_current_version:
	    s->current_version = parse_version(s, optarg);;
            break;
#endif
        case TCC_OPTION_HELP:
            x = OPT_HELP;
            goto extra_action;
        case TCC_OPTION_HELP2:
            x = OPT_HELP2;
            goto extra_action;
        case TCC_OPTION_print_search_dirs:
            x = OPT_PRINT_DIRS;
            goto extra_action;
        case TCC_OPTION_impdef:
            x = OPT_IMPDEF;
            goto extra_action;
        case TCC_OPTION_ar:
            x = OPT_AR;
        extra_action:
            if (NULL == argv[0]) /* from tcc_set_options() */
                return -1;
            if (!empty && x)
                return tcc_error_noabort("cannot parse %s here", r);
            --optind;
            *pargc = argc - optind;
            *pargv = argv + optind;
            return x;
        default:
unsupported_option:
            tcc_warning_c(warn_unsupported)("unsupported option '%s'", r);
            break;
        }
        empty = 0;
    }
    if (s->link_optind < s->link_argc)
        return tcc_error_noabort("argument to '-Wl,%s' is missing", s->link_argv[s->link_optind]);
    if (run) {
        if (*run && tcc_set_options(s, run) < 0)
            return -1;
        x = 0, r = 0;
        goto extra_action;
    }
    if (!empty)
        return 0;
    if (s->verbose == 2)
        return OPT_PRINT_DIRS;
    if (s->verbose)
        return OPT_V;
    return OPT_HELP;
}

LIBTCCAPI int tcc_set_options(TCCState *s, const char *r)
{
    char **argv = NULL;
    int argc = 0, ret;
    dynarray_add(&argv, &argc, 0);
    dynarray_split(&argv, &argc, r, 0);
    ret = tcc_parse_args(s, &argc, &argv);
    dynarray_reset(&argv, &argc);
    return ret;
}

PUB_FUNC void tcc_print_stats(TCCState *s1, unsigned total_time)
{
    if (!total_time)
        total_time = 1;
    fprintf(stderr, "# %d idents, %d lines, %u bytes\n"
                    "# %0.3f s, %u lines/s, %0.1f MB/s\n",
           total_idents, total_lines, total_bytes,
           (double)total_time/1000,
           (unsigned)total_lines*1000/total_time,
           (double)total_bytes/1000/total_time);
    fprintf(stderr, "# text %u, data.rw %u, data.ro %u, bss %u bytes\n",
           s1->total_output[0],
           s1->total_output[1],
           s1->total_output[2],
           s1->total_output[3]
           );
#ifdef MEM_DEBUG
    fprintf(stderr, "# memory usage");
#ifdef TCC_IS_NATIVE
    if (s1->run_size) {
        Section *s = s1->symtab;
        unsigned ms = s->data_offset + s->link->data_offset + s->hash->data_offset;
        unsigned rs = s1->run_size;
        fprintf(stderr, ": %d to run, %d symbols, %d other,",
            rs, ms, mem_cur_size - rs - ms);
    }
#endif
    fprintf(stderr, " %d max (bytes)\n", mem_max_size);
#endif
}
