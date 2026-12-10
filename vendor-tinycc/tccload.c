/*
 *  TinyC - user-mode loader for executable images
 *
 *  Loads an ELF executable (on ELF hosts) or a PE executable (on
 *  Windows hosts) into memory without the system loader: segments
 *  resp. sections are mapped, relocations applied, imports bound,
 *  initializers run, and the entry point called. Only
 *  position-independent images are supported. DT_NEEDED
 *  dependencies found next to the image are loaded recursively by
 *  this loader; other dependencies come from the host process.
 *
 *  In-process runs share the host's address space: the image's
 *  exit() family and atexit registrations are intercepted (the
 *  image's imports of them bind to shims in this file) so exit()
 *  returns control to the caller with the exit code instead of
 *  ending the host. A crash of the image still takes the host
 *  down; subprocess runs fork (POSIX) resp. CreateProcess on the
 *  backing file (Windows) and report the termination status.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 */

#include "tcc.h"

#include <setjmp.h>
#ifndef _WIN32
#include <signal.h>
#endif

/* The in-process run returns through the exit shim's longjmp (see
   tccload_exit_shim). This pair is the loader's own control flow:
   GCC's builtin setjmp/longjmp restores the saved stack directly,
   so returning from a run does not depend on the system unwinder
   walking the guest image's frames. Same choice as the error path
   in libtcc.c. The setjmp and longjmp below must stay a matched
   pair: both sides of each run use these two macros. (Unwinding
   that originates in the guest itself - its own longjmp, SEH or
   C++ exception handling - does go through the system unwinder;
   pe_load registers the image's function table with the host
   process so those walks can cross guest frames.) */
#if defined(_WIN32) && defined(__GNUC__)
#define TCCLOAD_SETJMP(buf) __builtin_setjmp(buf)
#define TCCLOAD_LONGJMP(buf, val) __builtin_longjmp(buf, val)
#else
#define TCCLOAD_SETJMP(buf) setjmp(buf)
#define TCCLOAD_LONGJMP(buf, val) longjmp(buf, val)
#endif

static char tccload_errbuf[512];

static int tccload_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tccload_errbuf, sizeof(tccload_errbuf), fmt, ap);
    va_end(ap);
    return -1;
}

LIBTCCAPI const char *tinyc_image_last_error(void)
{
    return tccload_errbuf;
}

/* exit interception state, shared by the ELF and PE halves: while
   an image runs in-process, its exit()/atexit imports point at the
   shims below, which operate on the currently running image. Runs
   are serialized by the caller; the pointer is saved/restored
   around nested runs. */
typedef struct TinycExitReg {
    void (*fn)(void *);
    void *arg;
    int on_exit_style; /* call fn(exit_code, arg) instead of fn(arg) */
} TinycExitReg;

struct TinycImage {
    int format; /* 1 = ELF, 2 = PE */
    char *name; /* display name */
    char *path; /* backing file, NULL for memory images */
    jmp_buf exit_jb;
    int exit_code;
    int running;
    TinycExitReg *exits;
    int nb_exits, cap_exits;
    /* ELF state */
    struct ElfObj *main_obj;
    struct ElfObj **all; /* every manually mapped object, main first */
    int nb_all, cap_all;
    unsigned char *file_copy; /* bytes of the main image (symtab use) */
    size_t file_size;
    /* PE state */
    void *pe_base;
    void *pe_ftable; /* RUNTIME_FUNCTION table registered with the
                        host process (points into the image), NULL
                        when the image has none or it is removed */
    int pe_ftable_count;
    int pe_attached; /* TLS attach callbacks ran (a run happened) */
    void **pe_modules; /* HMODULEs bound for imports */
    int nb_pe_modules, cap_pe_modules;
    char *pe_cmdline_a;
    wchar_t *pe_cmdline_w;
    /* Parsed argv for the current run: the guest CRT's __getmainargs
       lives in msvcrt.dll and reads the host command line, so the
       loader parses the built command line itself and hands the
       result to the __getmainargs shim (see pe_getmainargs_shim). */
    char *pe_argv_copy;    /* parsed ANSI argv strings (one copy) */
    char **pe_argv_a;      /* parsed ANSI argv, points into pe_argv_copy */
    wchar_t **pe_argv_w;   /* parsed wide argv (widened from pe_argv_a) */
    int pe_argc;           /* argument count for the current run */
};

static TinycImage *tccload_current;

static void tccload_exit_shim(int code)
{
    TinycImage *img = tccload_current;
    if (img && img->running) {
        img->exit_code = code;
        TCCLOAD_LONGJMP(img->exit_jb, 1);
    }
    _Exit(code);
}

static void tccload_run_exit_regs(TinycImage *img, int code)
{
    int i;
    for (i = img->nb_exits - 1; i >= 0; i--) {
        TinycExitReg *r = &img->exits[i];
        if (r->on_exit_style)
            ((void (*)(int, void*))r->fn)(code, r->arg);
        else
            r->fn(r->arg);
    }
    img->nb_exits = 0;
}

static int tccload_register_exit(TinycImage *img, void (*fn)(void*),
    void *arg, int on_exit_style)
{
    if (!img)
        return -1;
    if (img->nb_exits == img->cap_exits) {
        img->cap_exits = img->cap_exits ? img->cap_exits * 2 : 16;
        img->exits = tcc_realloc(img->exits,
            img->cap_exits * sizeof(TinycExitReg));
    }
    img->exits[img->nb_exits].fn = fn;
    img->exits[img->nb_exits].arg = arg;
    img->exits[img->nb_exits].on_exit_style = on_exit_style;
    img->nb_exits++;
    return 0;
}

static int tccload_atexit_shim(void (*fn)(void))
{
    return tccload_register_exit(tccload_current, (void (*)(void*))fn,
        NULL, 0);
}

static int tccload_cxa_atexit_shim(void (*fn)(void*), void *arg, void *dso)
{
    (void)dso;
    return tccload_register_exit(tccload_current, fn, arg, 0);
}

static int tccload_on_exit_shim(void (*fn)(int, void*), void *arg)
{
    return tccload_register_exit(tccload_current, (void (*)(void*))fn,
        arg, 1);
}

/* the MSVC CRT spells atexit registration _onexit and returns the
   registered function on success */
static void *tccload_onexit_shim(void (*fn)(void))
{
    if (tccload_register_exit(tccload_current, (void (*)(void*))fn,
            NULL, 0) != 0)
        return NULL;
    return (void*)fn;
}

/* the names an image may import that bind to the shims instead of
   the host C library */
static void *tccload_shim_for(const char *name)
{
    if (0 == strcmp(name, "exit") || 0 == strcmp(name, "_exit")
        || 0 == strcmp(name, "_Exit"))
        return (void*)tccload_exit_shim;
    if (0 == strcmp(name, "atexit"))
        return (void*)tccload_atexit_shim;
    if (0 == strcmp(name, "_onexit"))
        return (void*)tccload_onexit_shim;
    if (0 == strcmp(name, "__cxa_atexit"))
        return (void*)tccload_cxa_atexit_shim;
    if (0 == strcmp(name, "on_exit"))
        return (void*)tccload_on_exit_shim;
    return NULL;
}

/* Run 'entry' (an int (int, char**, char**) function) with the exit
   interception armed; on return or guest exit(), run the image's
   registered exit handlers and fill the status. */
static int tccload_run_entry(TinycImage *img,
    int (*entry)(int, char **, char **), int argc, char **argv,
    char **envp, TCCRunStatus *status)
{
    TinycImage *saved = tccload_current;
    int code;
    tccload_current = img;
    img->running = 1;
    img->exit_code = 0;
    if (TCCLOAD_SETJMP(img->exit_jb) == 0) {
        code = entry(argc, argv, envp);
        img->exit_code = code;
    }
    code = img->exit_code;
    img->running = 0;
    tccload_run_exit_regs(img, code);
    tccload_current = saved;
    status->kind = TCC_RUN_EXITED;
    status->exit_code = code;
    status->term_signal = 0;
    return 0;
}

static TinycImage *tccload_image_new(const char *name, const char *path)
{
    TinycImage *img = tcc_mallocz(sizeof(TinycImage));
    img->name = tcc_strdup(name);
    img->path = path ? tcc_strdup(path) : NULL;
    return img;
}

static unsigned char *tccload_read_file(const char *path, size_t *size_out)
{
    FILE *f = fopen(path, "rb");
    unsigned char *buf;
    long size;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) {
        fclose(f);
        return NULL;
    }
    buf = tcc_malloc(size ? size : 1);
    if (size && fread(buf, 1, size, f) != (size_t)size) {
        tcc_free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size_out = (size_t)size;
    return buf;
}

/* directory part of a path, as a fresh string ("" when none) */
static char *tccload_dir_of(const char *path)
{
    const char *slash = strrchr(path, '/');
#ifdef _WIN32
    const char *bslash = strrchr(path, '\\');
    if (bslash && (!slash || bslash > slash))
        slash = bslash;
#endif
    char *dir;
    if (!slash) {
        dir = tcc_malloc(2);
        strcpy(dir, ".");
        return dir;
    }
    dir = tcc_malloc(slash - path + 1);
    memcpy(dir, path, slash - path);
    dir[slash - path] = 0;
    return dir;
}

/* ------------------------------------------------------------- */
#if !defined(_WIN32) && defined(__ELF__)

#include <elf.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#if defined(__x86_64__)
# define TCCLOAD_HOST_MACHINE EM_X86_64
#elif defined(__aarch64__)
# define TCCLOAD_HOST_MACHINE EM_AARCH64
#elif defined(__riscv) && __riscv_xlen == 64
# define TCCLOAD_HOST_MACHINE EM_RISCV
#else
# define TCCLOAD_HOST_MACHINE EM_NONE
#endif

typedef struct ElfObj {
    char *name;          /* display name (soname or path) */
    char *dir;           /* directory for dependency resolution */
    unsigned char *base; /* load bias */
    uintptr_t map_lo;    /* page-aligned lowest vaddr (munmap anchor) */
    size_t map_size;
    Elf64_Dyn *dyn;
    Elf64_Sym *symtab;
    const char *strtab;
    size_t nsyms;
    const uint32_t *gnu_hash;
    const uint32_t *elf_hash; /* DT_HASH words: nbucket, nchain, bucket[], chain[] */
    Elf64_Rela *rela;
    size_t relasz;
    Elf64_Rela *jmprel;
    size_t pltrelsz;
    void *init_fn;
    void **init_array;
    size_t init_arraysz;
    void *fini_fn;
    void **fini_array;
    size_t fini_arraysz;
    char *runpath;       /* DT_RUNPATH/DT_RPATH with $ORIGIN expanded */
    void *dlhandle;      /* set when provided by dlopen instead */
    int inited;
    struct ElfObj **deps;
    int nb_deps, cap_deps;
    struct { uintptr_t vaddr; size_t memsz; uint32_t flags; } *loads;
    int nb_loads, cap_loads;
} ElfObj;

static Elf64_Sym *elf_sym_by_name(ElfObj *o, const char *name)
{
    if (o->dlhandle || !o->symtab)
        return NULL;
    if (o->gnu_hash) {
        const uint32_t *gh = o->gnu_hash;
        uint32_t nbuckets = gh[0], symoffset = gh[1];
        uint32_t bloom_size = gh[2], bloom_shift = gh[3];
        const uint64_t *bloom = (const uint64_t*)(gh + 4);
        const uint32_t *buckets = (const uint32_t*)(bloom + bloom_size);
        const uint32_t *chain = buckets + nbuckets;
        uint32_t h = 5381;
        const unsigned char *s = (const unsigned char*)name;
        uint32_t bucket;
        size_t i;
        while (*s)
            h = h * 33 + *s++;
        {
            uint64_t word = bloom[(h / 64) % bloom_size];
            if (((word >> (h % 64)) & 1) == 0
                || ((word >> ((h >> bloom_shift) % 64)) & 1) == 0)
                return NULL;
        }
        bucket = buckets[h % nbuckets];
        if (bucket < symoffset)
            return NULL;
        for (i = bucket; ; i++) {
            Elf64_Sym *sym = &o->symtab[i];
            uint32_t hv = chain[i - symoffset];
            if ((hv | 1) == (h | 1)
                && 0 == strcmp(o->strtab + sym->st_name, name))
                return sym;
            if (hv & 1)
                break;
        }
        return NULL;
    }
    if (o->elf_hash) {
        const uint32_t *eh = o->elf_hash;
        uint32_t nbucket = eh[0];
        const uint32_t *bucket = eh + 2;
        const uint32_t *chain = bucket + nbucket;
        uint32_t h = 0, g;
        const unsigned char *s = (const unsigned char*)name;
        size_t i;
        while (*s) {
            h = (h << 4) + *s++;
            g = h & 0xf0000000;
            if (g)
                h ^= g >> 24;
            h &= ~g;
        }
        for (i = nbucket ? bucket[h % nbucket] : 0; i; i = chain[i]) {
            Elf64_Sym *sym = &o->symtab[i];
            if (0 == strcmp(o->strtab + sym->st_name, name))
                return sym;
        }
        return NULL;
    }
    {
        size_t i;
        for (i = 1; i < o->nsyms; i++) {
            Elf64_Sym *sym = &o->symtab[i];
            if (sym->st_name
                && 0 == strcmp(o->strtab + sym->st_name, name))
                return sym;
        }
    }
    return NULL;
}

static void *elf_obj_export(ElfObj *o, const char *name)
{
    Elf64_Sym *sym;
    if (o->dlhandle)
        return dlsym(o->dlhandle, name);
    sym = elf_sym_by_name(o, name);
    if (!sym || sym->st_shndx == SHN_UNDEF || sym->st_value == 0)
        return NULL;
    return o->base + sym->st_value;
}

/* Global-scope resolution for the image group: shims first, then
   the main image, its dependencies in load order (manually mapped
   ones, then dlopen'ed ones), then the host process itself. */
static void *elf_resolve(TinycImage *img, const char *name,
    ElfObj *requester)
{
    void *addr;
    int i;
    (void)requester;
    addr = tccload_shim_for(name);
    if (addr)
        return addr;
    for (i = 0; i < img->nb_all; i++) {
        addr = elf_obj_export(img->all[i], name);
        if (addr)
            return addr;
    }
    return dlsym(RTLD_DEFAULT, name);
}

static void elf_group_add(TinycImage *img, ElfObj *o)
{
    if (img->nb_all == img->cap_all) {
        img->cap_all = img->cap_all ? img->cap_all * 2 : 8;
        img->all = tcc_realloc(img->all, img->cap_all * sizeof(ElfObj*));
    }
    img->all[img->nb_all++] = o;
}

static ElfObj *elf_group_find(TinycImage *img, const char *soname)
{
    int i;
    for (i = 0; i < img->nb_all; i++)
        if (0 == strcmp(img->all[i]->name, soname))
            return img->all[i];
    return NULL;
}

/* Map one ELF object from file bytes. The object is registered in
   the group before its dependencies are loaded, so circular
   DT_NEEDED graphs terminate. */
static ElfObj *elf_map_object(TinycImage *img, const unsigned char *data,
    size_t size, const char *name, const char *dir, int depth);

static int elf_load_needed(TinycImage *img, ElfObj *o, Elf64_Dyn *dyn_needed,
    int depth)
{
    const char *soname = o->strtab + dyn_needed->d_un.d_val;
    ElfObj *dep = elf_group_find(img, soname);
    if (!dep) {
        /* beside the needing object, beside the main image, then
           the needing object's runpath; the host process (dlopen)
           is the last resort */
        char *dirs[2];
        int di;
        dirs[0] = o->dir;
        dirs[1] = img->main_obj ? img->main_obj->dir : NULL;
        for (di = 0; di < 2 && !dep; di++) {
            char *path;
            size_t n;
            unsigned char *bytes;
            size_t bsize;
            if (!dirs[di])
                continue;
            n = strlen(dirs[di]) + strlen(soname) + 2;
            path = tcc_malloc(n);
            snprintf(path, n, "%s/%s", dirs[di], soname);
            bytes = tccload_read_file(path, &bsize);
            if (bytes) {
                char *ddir = tccload_dir_of(path);
                dep = elf_map_object(img, bytes, bsize, soname, ddir,
                    depth + 1);
                tcc_free(ddir);
                tcc_free(bytes);
            }
            tcc_free(path);
        }
        if (!dep && o->runpath) {
            char *copy = tcc_strdup(o->runpath), *tok, *save = NULL;
            for (tok = strtok_r(copy, ":", &save); tok && !dep;
                 tok = strtok_r(NULL, ":", &save)) {
                char *path;
                size_t n = strlen(tok) + strlen(soname) + 2;
                unsigned char *bytes;
                size_t bsize;
                path = tcc_malloc(n);
                snprintf(path, n, "%s/%s", tok, soname);
                bytes = tccload_read_file(path, &bsize);
                if (bytes) {
                    char *ddir = tccload_dir_of(path);
                    dep = elf_map_object(img, bytes, bsize, soname, ddir,
                        depth + 1);
                    tcc_free(ddir);
                    tcc_free(bytes);
                }
                tcc_free(path);
            }
            tcc_free(copy);
        }
        if (!dep) {
            void *h = dlopen(soname, RTLD_NOW | RTLD_GLOBAL);
            if (h) {
                dep = tcc_mallocz(sizeof(ElfObj));
                dep->name = tcc_strdup(soname);
                dep->dlhandle = h;
                elf_group_add(img, dep);
            }
        }
        if (!dep) {
            tccload_error("cannot load dependency '%s' of '%s': not "
                "found next to the image and dlopen failed (%s)",
                soname, o->name, dlerror());
            return -1;
        }
    }
    if (o->nb_deps == o->cap_deps) {
        o->cap_deps = o->cap_deps ? o->cap_deps * 2 : 4;
        o->deps = tcc_realloc(o->deps, o->cap_deps * sizeof(ElfObj*));
    }
    o->deps[o->nb_deps++] = dep;
    return 0;
}

static ElfObj *elf_map_object(TinycImage *img, const unsigned char *data,
    size_t size, const char *name, const char *dir, int depth)
{
    const Elf64_Ehdr *eh;
    ElfObj *o;
    size_t i;
    uintptr_t lo = (uintptr_t)-1, hi = 0;
    unsigned char *map = NULL;
    Elf64_Dyn *dyn = NULL;

    if (depth > 32) {
        tccload_error("dependency chain too deep at '%s'", name);
        return NULL;
    }
    if (size < sizeof(Elf64_Ehdr)
        || memcmp(data, ELFMAG, SELFMAG) != 0
        || data[EI_CLASS] != ELFCLASS64
        || data[EI_DATA] != ELFDATA2LSB) {
        tccload_error("'%s' is not a 64-bit little-endian ELF image",
            name);
        return NULL;
    }
    eh = (const Elf64_Ehdr*)data;
    if (eh->e_type != ET_DYN) {
        tccload_error("'%s' is not a position-independent executable "
            "(e_type %d): only ET_DYN images can be loaded", name,
            eh->e_type);
        return NULL;
    }
    if (eh->e_machine != TCCLOAD_HOST_MACHINE) {
        tccload_error("'%s' targets machine %d, this host runs %d: "
            "the loader runs native images only", name, eh->e_machine,
            TCCLOAD_HOST_MACHINE);
        return NULL;
    }
    if (eh->e_phoff + eh->e_phnum * sizeof(Elf64_Phdr) > size) {
        tccload_error("'%s' has a truncated program header table", name);
        return NULL;
    }
    {
        const Elf64_Phdr *ph = (const Elf64_Phdr*)(data + eh->e_phoff);
        for (i = 0; i < eh->e_phnum; i++) {
            if (ph[i].p_type != PT_LOAD)
                continue;
            if (ph[i].p_vaddr < lo)
                lo = ph[i].p_vaddr;
            if (ph[i].p_vaddr + ph[i].p_memsz > hi)
                hi = ph[i].p_vaddr + ph[i].p_memsz;
        }
    }
    if (lo == (uintptr_t)-1 || hi <= lo) {
        tccload_error("'%s' has no loadable segments", name);
        return NULL;
    }
    lo &= ~(uintptr_t)0xfff;
    hi = (hi + 0xfff) & ~(uintptr_t)0xfff;

    o = tcc_mallocz(sizeof(ElfObj));
    o->name = tcc_strdup(name);
    o->dir = tcc_strdup(dir ? dir : ".");
    o->map_size = hi - lo;
    map = mmap(NULL, o->map_size, PROT_NONE,
        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (map == MAP_FAILED) {
        tccload_error("cannot reserve %zu bytes for '%s'",
            o->map_size, name);
        tcc_free(o->name);
        tcc_free(o->dir);
        tcc_free(o);
        return NULL;
    }
    o->base = map - lo; /* load bias */
    o->map_lo = lo;

    {
        const Elf64_Phdr *ph = (const Elf64_Phdr*)(data + eh->e_phoff);
        for (i = 0; i < eh->e_phnum; i++) {
            unsigned char *dst;
            size_t seg_lo, seg_hi;
            if (ph[i].p_type == PT_DYNAMIC)
                dyn = (Elf64_Dyn*)(o->base + ph[i].p_vaddr);
            if (ph[i].p_type != PT_LOAD)
                continue;
            if (ph[i].p_offset + ph[i].p_filesz > size) {
                tccload_error("'%s' has a truncated segment", name);
                goto fail;
            }
            if (o->nb_loads == o->cap_loads) {
                o->cap_loads = o->cap_loads ? o->cap_loads * 2 : 8;
                o->loads = tcc_realloc(o->loads,
                    o->cap_loads * sizeof(*o->loads));
            }
            o->loads[o->nb_loads].vaddr = ph[i].p_vaddr;
            o->loads[o->nb_loads].memsz = ph[i].p_memsz;
            o->loads[o->nb_loads].flags = ph[i].p_flags;
            o->nb_loads++;
            seg_lo = ph[i].p_vaddr & ~(uintptr_t)0xfff;
            seg_hi = (ph[i].p_vaddr + ph[i].p_memsz + 0xfff)
                & ~(uintptr_t)0xfff;
            dst = mmap(o->base + seg_lo, seg_hi - seg_lo,
                PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
            if (dst == MAP_FAILED) {
                tccload_error("cannot map a segment of '%s'", name);
                goto fail;
            }
            memcpy(o->base + ph[i].p_vaddr, data + ph[i].p_offset,
                ph[i].p_filesz);
            if (ph[i].p_memsz > ph[i].p_filesz)
                memset(o->base + ph[i].p_vaddr + ph[i].p_filesz, 0,
                    ph[i].p_memsz - ph[i].p_filesz);
        }
    }
    if (!dyn) {
        tccload_error("'%s' has no dynamic section", name);
        goto fail;
    }
    o->dyn = dyn;

    /* register before loading dependencies (circular graphs) */
    elf_group_add(img, o);

    {
        Elf64_Dyn *d;
        const char *rpath = NULL;
        for (d = dyn; d->d_tag != DT_NULL; d++) {
            switch (d->d_tag) {
            case DT_STRTAB:
                o->strtab = (const char*)(o->base + d->d_un.d_ptr);
                break;
            case DT_SYMTAB:
                o->symtab = (Elf64_Sym*)(o->base + d->d_un.d_ptr);
                break;
            case DT_GNU_HASH:
                o->gnu_hash = (const uint32_t*)(o->base + d->d_un.d_ptr);
                break;
            case DT_HASH:
                o->elf_hash = (const uint32_t*)(o->base + d->d_un.d_ptr);
                break;
            case DT_RELA:
                o->rela = (Elf64_Rela*)(o->base + d->d_un.d_ptr);
                break;
            case DT_RELASZ:
                o->relasz = d->d_un.d_val;
                break;
            case DT_JMPREL:
                o->jmprel = (Elf64_Rela*)(o->base + d->d_un.d_ptr);
                break;
            case DT_PLTRELSZ:
                o->pltrelsz = d->d_un.d_val;
                break;
            case DT_INIT:
                o->init_fn = (void*)(o->base + d->d_un.d_ptr);
                break;
            case DT_INIT_ARRAY:
                o->init_array = (void**)(o->base + d->d_un.d_ptr);
                break;
            case DT_INIT_ARRAYSZ:
                o->init_arraysz = d->d_un.d_val;
                break;
            case DT_FINI:
                o->fini_fn = (void*)(o->base + d->d_un.d_ptr);
                break;
            case DT_FINI_ARRAY:
                o->fini_array = (void**)(o->base + d->d_un.d_ptr);
                break;
            case DT_FINI_ARRAYSZ:
                o->fini_arraysz = d->d_un.d_val;
                break;
            case DT_RUNPATH:
            case DT_RPATH:
                rpath = (const char*)(uintptr_t)d->d_un.d_val; /* offset for now */
                break;
            }
        }
        if (!o->strtab || !o->symtab) {
            tccload_error("'%s' has no symbol table", name);
            goto fail;
        }
        /* symbol count from the hash tables */
        if (o->gnu_hash) {
            const uint32_t *gh = o->gnu_hash;
            uint32_t nbuckets = gh[0], symoffset = gh[1];
            const uint32_t *buckets =
                (const uint32_t*)((const uint64_t*)(gh + 4) + gh[2]);
            const uint32_t *chain = buckets + nbuckets;
            uint32_t max = symoffset;
            uint32_t b;
            for (b = 0; b < nbuckets; b++) {
                uint32_t v = buckets[b];
                if (v >= symoffset) {
                    uint32_t j = v;
                    while ((chain[j - symoffset] & 1) == 0)
                        j++;
                    if (j + 1 > max)
                        max = j + 1;
                }
            }
            o->nsyms = max;
        } else if (o->elf_hash) {
            o->nsyms = o->elf_hash[1];
        }
        if (rpath) {
            /* $ORIGIN expands to the object's own directory */
            const char *rp = o->strtab + (uintptr_t)rpath;
            const char *origin = strstr(rp, "$ORIGIN");
            if (origin) {
                size_t n = strlen(rp) + strlen(o->dir) + 1;
                char *exp = tcc_malloc(n);
                snprintf(exp, n, "%.*s%s%s",
                    (int)(origin - rp), rp, o->dir, origin + 7);
                o->runpath = exp;
            } else {
                o->runpath = tcc_strdup(rp);
            }
        }
        for (d = dyn; d->d_tag != DT_NULL; d++) {
            if (d->d_tag == DT_NEEDED) {
                if (elf_load_needed(img, o, d, depth) < 0)
                    goto fail;
            }
        }
    }
    return o;

fail:
    /* the object stays in the group list; the top-level load aborts
       and tinyc_image_free() releases the partial mapping */
    return NULL;
}

/* The TLS relocation families of each host architecture (GD, LD,
 * IE, LE and TLSDESC forms). A manually loaded module is not
 * registered with the system dynamic linker, so no TLS block can
 * be allocated for it and none of these can be honoured; they are
 * recognised here so the failure names TLS instead of surfacing
 * as a bare relocation number. */
static int elf_reloc_is_tls(uint32_t type)
{
#if defined(__x86_64__)
    /* DTPMOD64, DTPOFF64, TPOFF64, TLSGD, TLSLD, DTPOFF32,
     * GOTTPOFF, TPOFF32, GOTPC32_TLSDESC, TLSDESC_CALL, TLSDESC */
    return type == 16 || type == 17 || type == 18 || type == 19
        || type == 20 || type == 21 || type == 22 || type == 23
        || type == 34 || type == 35 || type == 36;
#elif defined(__aarch64__)
    /* the aarch64 TLS block: TLSGD 512 .. TLSDESC_CALL 575 */
    return type >= 512 && type <= 575;
#elif defined(__riscv) && __riscv_xlen == 64
    /* TLS_GD_HI20, TLS_GOT_HI20, TLS_TPREL_HI20/ADD/LO12_I/LO12_S,
     * TLSDESC_HI20/LOAD/ADD/CALL */
    return (type >= 9 && type <= 14)
        || (type >= 62 && type <= 65);
#else
    (void)type;
    return 0;
#endif
}

static int elf_apply_relocs(TinycImage *img, ElfObj *o, Elf64_Rela *rel,
    size_t total)
{
    size_t i, n = total / sizeof(Elf64_Rela);
    for (i = 0; i < n; i++) {
        Elf64_Rela *r = &rel[i];
        uint32_t type = (uint32_t)ELF64_R_TYPE(r->r_info);
        uint32_t symidx = (uint32_t)ELF64_R_SYM(r->r_info);
        unsigned char *where = o->base + r->r_offset;
        Elf64_Sym *sym = symidx ? &o->symtab[symidx] : NULL;
        const char *sname = sym ? o->strtab + sym->st_name : "";
        uint64_t S = 0, A = (uint64_t)r->r_addend;
        if (sym && sym->st_shndx != SHN_UNDEF)
            S = (uint64_t)(uintptr_t)(o->base + sym->st_value);
        else if (sym) {
            int weak = ELF64_ST_BIND(sym->st_info) == STB_WEAK;
            void *addr = elf_resolve(img, sname, o);
            if (!addr) {
                if (weak) {
                    S = 0;
                } else {
                    tccload_error("'%s': undefined symbol '%s'",
                        o->name, sname);
                    return -1;
                }
            } else {
                S = (uint64_t)(uintptr_t)addr;
            }
        }
        switch (type) {
#if defined(__x86_64__)
        case R_X86_64_NONE:
            break;
        case R_X86_64_RELATIVE:
            *(uint64_t*)where = (uint64_t)(uintptr_t)o->base + A;
            break;
        case R_X86_64_64:
            *(uint64_t*)where = S + A;
            break;
        case R_X86_64_GLOB_DAT:
        case R_X86_64_JUMP_SLOT:
            *(uint64_t*)where = S;
            break;
        case R_X86_64_COPY:
            if (sym)
                memcpy(where, (void*)(uintptr_t)S, sym->st_size);
            break;
        case R_X86_64_IRELATIVE: {
            void *(*resolver)(void) =
                (void *(*)(void))(o->base + r->r_addend);
            *(uint64_t*)where = (uint64_t)(uintptr_t)resolver();
            break;
        }
        case R_X86_64_PC32:
            *(uint32_t*)where = (uint32_t)(S + A -
                (uint64_t)(uintptr_t)where);
            break;
#elif defined(__aarch64__)
        case R_AARCH64_NONE:
            break;
        case R_AARCH64_RELATIVE:
            *(uint64_t*)where = (uint64_t)(uintptr_t)o->base + A;
            break;
        case R_AARCH64_ABS64:
            *(uint64_t*)where = S + A;
            break;
        case R_AARCH64_GLOB_DAT:
        case R_AARCH64_JUMP_SLOT:
            *(uint64_t*)where = S;
            break;
        case R_AARCH64_COPY:
            if (sym)
                memcpy(where, (void*)(uintptr_t)S, sym->st_size);
            break;
        case R_AARCH64_IRELATIVE: {
            void *(*resolver)(void) =
                (void *(*)(void))(o->base + r->r_addend);
            *(uint64_t*)where = (uint64_t)(uintptr_t)resolver();
            break;
        }
#elif defined(__riscv) && __riscv_xlen == 64
        case R_RISCV_NONE:
            break;
        case R_RISCV_RELATIVE:
            *(uint64_t*)where = (uint64_t)(uintptr_t)o->base + A;
            break;
        case 2 /* R_RISCV_64 */:
            *(uint64_t*)where = S + A;
            break;
        case R_RISCV_COPY:
            if (sym)
                memcpy(where, (void*)(uintptr_t)S, sym->st_size);
            break;
        case R_RISCV_JUMP_SLOT:
            *(uint64_t*)where = S;
            break;
        case R_RISCV_IRELATIVE: {
            void *(*resolver)(void) =
                (void *(*)(void))(o->base + r->r_addend);
            *(uint64_t*)where = (uint64_t)(uintptr_t)resolver();
            break;
        }
#endif
        default:
            if (elf_reloc_is_tls(type)) {
                tccload_error("'%s': TLS relocation type %u "
                    "(symbol '%s'): the loader does not support "
                    "guest TLS - a manually loaded module is not "
                    "registered with the system dynamic linker, "
                    "so no TLS block can be allocated for it",
                    o->name, type, sname);
                return -1;
            }
            tccload_error("'%s': unsupported relocation type %u "
                "(symbol '%s')", o->name, type, sname);
            return -1;
        }
    }
    return 0;
}

static int elf_relocate_object(TinycImage *img, ElfObj *o)
{
    uintptr_t jmprel_lo, jmprel_hi, rela_lo, rela_hi;
    if (o->dlhandle || !o->base)
        return 0;
    if (o->rela && o->relasz) {
        if (elf_apply_relocs(img, o, o->rela, o->relasz) < 0)
            return -1;
    }
    /* DT_JMPREL is usually a tail of the DT_RELA range; apply it
       separately only when it lies outside */
    jmprel_lo = (uintptr_t)o->jmprel;
    jmprel_hi = jmprel_lo + o->pltrelsz;
    rela_lo = (uintptr_t)o->rela;
    rela_hi = rela_lo + o->relasz;
    if (o->jmprel && o->pltrelsz
        && !(jmprel_lo >= rela_lo && jmprel_hi <= rela_hi)) {
        if (elf_apply_relocs(img, o, o->jmprel, o->pltrelsz) < 0)
            return -1;
    }
    return 0;
}

static int elf_protect_object(ElfObj *o)
{
    int i;
    for (i = 0; i < o->nb_loads; i++) {
        int prot = 0;
        size_t seg_lo, seg_hi;
        if (o->loads[i].flags & PF_R)
            prot |= PROT_READ;
        if (o->loads[i].flags & PF_W)
            prot |= PROT_WRITE;
        if (o->loads[i].flags & PF_X)
            prot |= PROT_EXEC;
        seg_lo = o->loads[i].vaddr & ~(uintptr_t)0xfff;
        seg_hi = (o->loads[i].vaddr + o->loads[i].memsz + 0xfff)
            & ~(uintptr_t)0xfff;
        if (mprotect(o->base + seg_lo, seg_hi - seg_lo, prot) < 0) {
            tccload_error("cannot set segment protections on '%s'",
                o->name);
            return -1;
        }
    }
    return 0;
}

/* The main image's file bytes are kept, so 'main' can also be found
   in the static symbol table when it is not exported. */
static void *elf_file_symtab_main(TinycImage *img)
{
    const unsigned char *data = img->file_copy;
    const Elf64_Ehdr *eh;
    const Elf64_Shdr *sh;
    size_t i;
    if (!data || img->file_size < sizeof(Elf64_Ehdr))
        return NULL;
    eh = (const Elf64_Ehdr*)data;
    if (eh->e_shoff == 0 || eh->e_shentsize < sizeof(Elf64_Shdr))
        return NULL;
    sh = (const Elf64_Shdr*)(data + eh->e_shoff);
    for (i = 0; i < eh->e_shnum; i++) {
        const Elf64_Sym *syms;
        const char *strs;
        size_t j, n;
        if (sh[i].sh_type != SHT_SYMTAB)
            continue;
        if (sh[i].sh_offset + sh[i].sh_size > img->file_size
            || sh[sh[i].sh_link].sh_offset
                + sh[sh[i].sh_link].sh_size > img->file_size)
            continue;
        syms = (const Elf64_Sym*)(data + sh[i].sh_offset);
        strs = (const char*)(data + sh[sh[i].sh_link].sh_offset);
        n = sh[i].sh_size / sizeof(Elf64_Sym);
        for (j = 0; j < n; j++) {
            if (syms[j].st_name
                && 0 == strcmp(strs + syms[j].st_name, "main")
                && syms[j].st_shndx != SHN_UNDEF)
                return img->main_obj->base + syms[j].st_value;
        }
    }
    return NULL;
}

static void elf_run_inits(TinycImage *img, ElfObj *o)
{
    int i;
    size_t j;
    if (!o || o->dlhandle || o->inited)
        return;
    o->inited = 1;
    for (i = 0; i < o->nb_deps; i++)
        elf_run_inits(img, o->deps[i]);
    if (o->init_fn)
        ((void (*)(void))o->init_fn)();
    if (o->init_array) {
        size_t n = o->init_arraysz / sizeof(void*);
        for (j = 0; j < n; j++)
            if (o->init_array[j])
                ((void (*)(void))o->init_array[j])();
    }
    (void)img;
}

static void elf_run_finis(ElfObj *o)
{
    size_t j;
    if (!o || o->dlhandle || !o->inited)
        return;
    if (o->fini_array) {
        size_t n = o->fini_arraysz / sizeof(void*);
        for (j = n; j-- > 0; )
            if (o->fini_array[j])
                ((void (*)(void))o->fini_array[j])();
    }
    if (o->fini_fn)
        ((void (*)(void))o->fini_fn)();
    o->inited = 0;
}

static TinycImage *elf_load(const unsigned char *data, size_t size,
    const char *name, const char *path)
{
    TinycImage *img = tccload_image_new(name, path);
    char *dir = path ? tccload_dir_of(path) : NULL;
    ElfObj *main_obj;
    int i;
    img->format = 1;
    img->file_copy = tcc_malloc(size ? size : 1);
    memcpy(img->file_copy, data, size);
    img->file_size = size;
    main_obj = elf_map_object(img, data, size, name,
        dir ? dir : ".", 0);
    tcc_free(dir);
    if (!main_obj)
        goto fail;
    img->main_obj = main_obj;
    for (i = 0; i < img->nb_all; i++) {
        if (elf_relocate_object(img, img->all[i]) < 0)
            goto fail;
    }
    /* segment protections go on last, once relocations are in */
    for (i = 0; i < img->nb_all; i++) {
        if (img->all[i]->base
            && elf_protect_object(img->all[i]) < 0)
            goto fail;
    }
    return img;

fail:
    tinyc_image_free(img);
    return NULL;
}

static int elf_run(TinycImage *img, int mode, int argc, char **argv,
    TCCRunStatus *status)
{
    void *main_fn;
    if (mode == TCC_RUN_SUBPROCESS) {
        pid_t pid;
        int wst;
        fflush(NULL);
        pid = fork();
        if (pid < 0)
            return tccload_error("fork failed");
        if (pid == 0) {
            TCCRunStatus st;
            int r;
            tinyc_child_reset_signals();
            r = elf_run(img, TCC_RUN_IN_PROCESS, argc, argv, &st);
            tinyc_child_flush_std();
            _exit(r < 0 ? 127 : st.exit_code);
        }
        while (waitpid(pid, &wst, 0) < 0) {
            if (errno != EINTR)
                return tccload_error("waitpid failed");
        }
        if (WIFEXITED(wst)) {
            status->kind = TCC_RUN_EXITED;
            status->exit_code = WEXITSTATUS(wst);
        } else if (WIFSIGNALED(wst)) {
            status->kind = TCC_RUN_SIGNALED;
            status->term_signal = WTERMSIG(wst);
        }
        return 0;
    }
    main_fn = elf_obj_export(img->main_obj, "main");
    if (!main_fn)
        main_fn = elf_file_symtab_main(img);
    if (!main_fn)
        return tccload_error("'%s' exports no 'main' entry",
            img->name);
    elf_run_inits(img, img->main_obj);
    return tccload_run_entry(img, (int (*)(int, char **, char **))main_fn,
        argc, argv, environ, status);
}

#endif /* ELF hosts */

/* ------------------------------------------------------------- */
#if defined(_WIN32)

static const char *pe_cmdline_a_shim(void);
static const wchar_t *pe_cmdline_w_shim(void);
static int pe_getmainargs_shim(int *pargc, char ***pargv, char ***penv,
    int globb, void *startinfo);
static int pe_wgetmainargs_shim(int *pargc, wchar_t ***pargv,
    wchar_t ***penv, int globb, void *startinfo);

static void *pe_shim_for(TinycImage *img, const char *dll, const char *name)
{
    void *addr = tccload_shim_for(name);
    (void)dll;
    if (addr)
        return addr;
    if (0 == strcmp(name, "GetCommandLineA"))
        return (void*)pe_cmdline_a_shim;
    if (0 == strcmp(name, "GetCommandLineW"))
        return (void*)pe_cmdline_w_shim;
    if (0 == strcmp(name, "__getmainargs"))
        return (void*)pe_getmainargs_shim;
    if (0 == strcmp(name, "__wgetmainargs"))
        return (void*)pe_wgetmainargs_shim;
    (void)img;
    return NULL;
}

static const char *pe_cmdline_a_shim(void)
{
    TinycImage *img = tccload_current;
    if (img && img->pe_cmdline_a)
        return img->pe_cmdline_a;
    return GetCommandLineA();
}

static const wchar_t *pe_cmdline_w_shim(void)
{
    TinycImage *img = tccload_current;
    if (img && img->pe_cmdline_w)
        return img->pe_cmdline_w;
    return GetCommandLineW();
}

/* The guest CRT startup (_start in crt1.c) fetches argc/argv with
   __getmainargs, which lives in msvcrt.dll: its internal
   GetCommandLineA call never reaches this loader's GetCommandLine
   shim, so without interception the guest parses the host
   process's command line instead of the one pe_build_cmdlines
   built for this run. Intercept the guest's import instead: let
   the real implementation do its environment setup, then replace
   the host command line's parse with this run's parsed argv. */
typedef struct { int newmode; } TinycStartupInfo;
typedef int (*pe_getmainargs_fn)(int *, char ***, char ***,
    int, TinycStartupInfo *);
typedef int (*pe_wgetmainargs_fn)(int *, wchar_t ***, wchar_t ***,
    int, TinycStartupInfo *);

static int pe_getmainargs_shim(int *pargc, char ***pargv, char ***penv,
    int globb, void *startinfo)
{
    TinycImage *img = tccload_current;
    HMODULE msvcrt = GetModuleHandleA("msvcrt.dll");
    pe_getmainargs_fn real;
    int rc;
    if (!msvcrt)
        msvcrt = LoadLibraryA("msvcrt.dll");
    real = msvcrt
        ? (pe_getmainargs_fn)GetProcAddress(msvcrt, "__getmainargs")
        : NULL;
    if (!real)
        return -1;
    rc = real(pargc, pargv, penv, globb,
        (TinycStartupInfo*)startinfo);
    if (img && img->pe_argv_a) {
        *pargc = img->pe_argc;
        *pargv = img->pe_argv_a;
    }
    return rc;
}

static int pe_wgetmainargs_shim(int *pargc, wchar_t ***pargv,
    wchar_t ***penv, int globb, void *startinfo)
{
    TinycImage *img = tccload_current;
    HMODULE msvcrt = GetModuleHandleA("msvcrt.dll");
    pe_wgetmainargs_fn real;
    int rc;
    if (!msvcrt)
        msvcrt = LoadLibraryA("msvcrt.dll");
    real = msvcrt
        ? (pe_wgetmainargs_fn)GetProcAddress(msvcrt, "__wgetmainargs")
        : NULL;
    if (!real)
        return -1;
    rc = real(pargc, pargv, penv, globb,
        (TinycStartupInfo*)startinfo);
    if (img && img->pe_argv_w) {
        *pargc = img->pe_argc;
        *pargv = img->pe_argv_w;
    }
    return rc;
}

static IMAGE_NT_HEADERS *pe_nt(TinycImage *img, const unsigned char *data)
{
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER*)data;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return NULL;
    return (IMAGE_NT_HEADERS*)(data + dos->e_lfanew);
}

/* The dynamic function table API lives in ntdll and is resolved at
   runtime, the same way __getmainargs is resolved above: this file
   is compiled by several host toolchains whose Windows headers and
   import libraries do not all carry it. Resolution happens once;
   loads are serialized by the caller like the rest of this file's
   global state. */
typedef BOOLEAN (WINAPI *pe_add_function_table_fn)(PRUNTIME_FUNCTION,
    DWORD, DWORD64);
typedef BOOLEAN (WINAPI *pe_delete_function_table_fn)(PRUNTIME_FUNCTION);

static pe_add_function_table_fn pe_add_ft;
static pe_delete_function_table_fn pe_delete_ft;
static int pe_ft_api_state; /* 0 = unresolved, 1 = ready, -1 = absent */

static int pe_resolve_ft_api(void)
{
    HMODULE ntdll;
    if (pe_ft_api_state)
        return pe_ft_api_state > 0 ? 0 : -1;
    pe_ft_api_state = -1;
    ntdll = GetModuleHandleA("ntdll.dll");
    if (ntdll) {
        pe_add_ft = (pe_add_function_table_fn)GetProcAddress(ntdll,
            "RtlAddFunctionTable");
        pe_delete_ft = (pe_delete_function_table_fn)GetProcAddress(
            ntdll, "RtlDeleteFunctionTable");
        if (pe_add_ft && pe_delete_ft)
            pe_ft_api_state = 1;
    }
    return pe_ft_api_state > 0 ? 0 : -1;
}

/* Register the image's function table (the .pdata section, named
   by the exception data directory) with the host process. The
   image is mapped by this loader, not by the system loader, so
   without this the system unwinder has no entry for the image's
   frames: an unwind that must cross them - the guest's own
   longjmp, SEH or C++ exception handling - misreads the first
   guest frame as a leaf frame and raises STATUS_BAD_FUNCTION_TABLE
   on real Windows. The table entries are RVAs; the registration
   hands the unwinder the table together with the load base. An
   image without a table has no frames to walk and is not an error.
   On success the table is recorded on the image so
   tinyc_image_free can remove it before the mapping is released. */
static int pe_register_function_table(TinycImage *img,
    unsigned char *base, IMAGE_DATA_DIRECTORY *dir, const char *name)
{
    PRUNTIME_FUNCTION table;
    DWORD count;
    if (dir->Size < sizeof(RUNTIME_FUNCTION))
        return 0;
    table = (PRUNTIME_FUNCTION)(base + dir->VirtualAddress);
    count = dir->Size / sizeof(RUNTIME_FUNCTION);
    if (pe_resolve_ft_api() != 0) {
        tccload_error("'%s': the host process does not provide "
            "RtlAddFunctionTable, so the image's function table "
            "cannot be registered", name);
        return -1;
    }
    if (!pe_add_ft(table, count, (DWORD64)(uintptr_t)base)) {
        tccload_error("'%s': RtlAddFunctionTable failed for the "
            "image's function table", name);
        return -1;
    }
    img->pe_ftable = table;
    img->pe_ftable_count = (int)count;
    return 0;
}

static void pe_unregister_function_table(TinycImage *img)
{
    if (pe_resolve_ft_api() == 0)
        pe_delete_ft((PRUNTIME_FUNCTION)img->pe_ftable);
    img->pe_ftable = NULL;
    img->pe_ftable_count = 0;
}

static TinycImage *pe_load(const unsigned char *data, size_t size,
    const char *name, const char *path)
{
    IMAGE_NT_HEADERS *nt;
    IMAGE_SECTION_HEADER *sec;
    TinycImage *img;
    unsigned char *base;
    DWORD i;
    uintptr_t delta;
    IMAGE_DATA_DIRECTORY *dirs;

    if (size < sizeof(IMAGE_DOS_HEADER)) {
        tccload_error("'%s' is too small to be a PE image", name);
        return NULL;
    }
    nt = pe_nt(NULL, data);
    if (!nt || nt->Signature != IMAGE_NT_SIGNATURE
        || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        tccload_error("'%s' is not a 64-bit PE image", name);
        return NULL;
    }
#if defined(_M_X64)
    if (nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) {
        tccload_error("'%s' targets machine 0x%x, this host runs "
            "AMD64: the loader runs native images only", name,
            nt->FileHeader.Machine);
        return NULL;
    }
#elif defined(_M_ARM64)
    if (nt->FileHeader.Machine != IMAGE_FILE_MACHINE_ARM64) {
        tccload_error("'%s' targets machine 0x%x, this host runs "
            "ARM64: the loader runs native images only", name,
            nt->FileHeader.Machine);
        return NULL;
    }
#endif
    dirs = nt->OptionalHeader.DataDirectory;
    img = tccload_image_new(name, path);
    img->format = 2;

    base = VirtualAlloc((void*)(uintptr_t)nt->OptionalHeader.ImageBase,
        nt->OptionalHeader.SizeOfImage, MEM_RESERVE | MEM_COMMIT,
        PAGE_READWRITE);
    if (!base)
        base = VirtualAlloc(NULL, nt->OptionalHeader.SizeOfImage,
            MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!base) {
        tccload_error("cannot reserve %lu bytes for '%s'",
            nt->OptionalHeader.SizeOfImage, name);
        goto fail;
    }
    img->pe_base = base;
    delta = (uintptr_t)base - nt->OptionalHeader.ImageBase;
    if (delta != 0
        && dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size == 0) {
        tccload_error("'%s' has no relocation directory and its "
            "preferred base is taken: only relocatable (PIE) images "
            "can be loaded", name);
        goto fail;
    }
    memcpy(base, data, nt->OptionalHeader.SizeOfHeaders);
    sec = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (sec[i].SizeOfRawData == 0)
            continue;
        if (sec[i].PointerToRawData + sec[i].SizeOfRawData > size) {
            tccload_error("'%s' has a truncated section", name);
            goto fail;
        }
        memcpy(base + sec[i].VirtualAddress,
            data + sec[i].PointerToRawData, sec[i].SizeOfRawData);
    }
    nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    dirs = nt->OptionalHeader.DataDirectory;
    sec = IMAGE_FIRST_SECTION(nt);

    /* base relocations */
    if (delta != 0) {
        IMAGE_BASE_RELOCATION *blk = (IMAGE_BASE_RELOCATION*)
            (base + dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress);
        unsigned char *end = (unsigned char*)blk
            + dirs[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size;
        while ((unsigned char*)blk < end && blk->SizeOfBlock >=
               sizeof(IMAGE_BASE_RELOCATION)) {
            WORD *entries = (WORD*)(blk + 1);
            DWORD n = (blk->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION))
                / sizeof(WORD);
            DWORD j;
            for (j = 0; j < n; j++) {
                int type = entries[j] >> 12;
                unsigned char *where = base + blk->VirtualAddress
                    + (entries[j] & 0xfff);
                switch (type) {
                case IMAGE_REL_BASED_ABSOLUTE:
                    break;
                case IMAGE_REL_BASED_DIR64:
                    *(uintptr_t*)where += delta;
                    break;
                case IMAGE_REL_BASED_HIGHLOW:
                    *(DWORD*)where += (DWORD)delta;
                    break;
                default:
                    tccload_error("'%s': unsupported base relocation "
                        "type %d", name, type);
                    goto fail;
                }
            }
            blk = (IMAGE_BASE_RELOCATION*)((unsigned char*)blk
                + blk->SizeOfBlock);
        }
    }

    if (dirs[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].Size != 0) {
        tccload_error("'%s' uses delay-loaded imports, which the "
            "loader does not bind", name);
        goto fail;
    }

    /* imports */
    if (dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].Size != 0) {
        IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR*)
            (base + dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
        for (; imp->Name; imp++) {
            const char *dll = (const char*)(base + imp->Name);
            HMODULE hmod = LoadLibraryA(dll);
            IMAGE_THUNK_DATA *oft, *ft;
            if (!hmod) {
                tccload_error("'%s': cannot load imported DLL '%s'",
                    name, dll);
                goto fail;
            }
            if (img->nb_pe_modules == img->cap_pe_modules) {
                img->cap_pe_modules = img->cap_pe_modules
                    ? img->cap_pe_modules * 2 : 8;
                img->pe_modules = tcc_realloc(img->pe_modules,
                    img->cap_pe_modules * sizeof(void*));
            }
            img->pe_modules[img->nb_pe_modules++] = hmod;
            oft = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk
                ? imp->OriginalFirstThunk : imp->FirstThunk));
            ft = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
            for (; oft->u1.AddressOfData; oft++, ft++) {
                void *addr;
                if (IMAGE_SNAP_BY_ORDINAL(oft->u1.Ordinal)) {
                    addr = (void*)GetProcAddress(hmod,
                        MAKEINTRESOURCEA(
                            IMAGE_ORDINAL(oft->u1.Ordinal)));
                } else {
                    IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME*)
                        (base + (uintptr_t)oft->u1.AddressOfData);
                    addr = pe_shim_for(img, dll, (const char*)ibn->Name);
                    if (!addr)
                        addr = (void*)GetProcAddress(hmod,
                            (const char*)ibn->Name);
                }
                if (!addr) {
                    tccload_error("'%s': cannot resolve import from "
                        "'%s'", name, dll);
                    goto fail;
                }
                ft->u1.Function = (uintptr_t)addr;
            }
        }
    }

    /* section protections */
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        DWORD prot = PAGE_READONLY, old;
        DWORD chars = sec[i].Characteristics;
        size_t span = sec[i].Misc.VirtualSize
            ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        if (chars & IMAGE_SCN_MEM_EXECUTE)
            prot = (chars & IMAGE_SCN_MEM_WRITE)
                ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
        else if (chars & IMAGE_SCN_MEM_WRITE)
            prot = PAGE_READWRITE;
        if (span)
            VirtualProtect(base + sec[i].VirtualAddress, span, prot,
                &old);
    }

    /* make the image's frames walkable by the host unwinder */
    if (pe_register_function_table(img, base,
            &dirs[IMAGE_DIRECTORY_ENTRY_EXCEPTION], name) != 0)
        goto fail;
    return img;

fail:
    tinyc_image_free(img);
    return NULL;
}

static void pe_call_tls_callbacks(TinycImage *img, DWORD reason)
{
    unsigned char *base = img->pe_base;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS*)
        (base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir =
        &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS];
    IMAGE_TLS_DIRECTORY *tls;
    uintptr_t *cb;
    if (dir->Size == 0)
        return;
    tls = (IMAGE_TLS_DIRECTORY*)(base + dir->VirtualAddress);
    if (!tls->AddressOfCallBacks)
        return;
    /* The directory's pointer fields went through base relocation
       with the rest of the image, so AddressOfCallBacks and the
       callback entries already hold runtime addresses. */
    cb = (uintptr_t*)(uintptr_t)tls->AddressOfCallBacks;
    for (; *cb; cb++)
        ((void (*)(void*, DWORD, void*))(uintptr_t)*cb)(
            base, reason, NULL);
}

/* Quote one command-line argument following the Windows rules:
   the argument is wrapped in quotes, and a run of backslashes is
   doubled only where it precedes a quote (an embedded one, which
   is then escaped, or the closing quote). Everywhere else
   backslashes are literal. Same quoting as the run machinery in
   tccrun.c, and the exact inverse of pe_parse_one_arg below. */
static void pe_quote_arg(char **out, const char *arg)
{
    char *p = *out;
    const char *s;
    int n;
    *p++ = '"';
    for (s = arg; ; s++) {
        n = 0;
        while (*s == '\\')
            s++, n++;
        if (*s == 0) {
            /* the run precedes the closing quote: double it */
            while (n--)
                *p++ = '\\', *p++ = '\\';
            break;
        }
        if (*s == '"') {
            while (n--)
                *p++ = '\\', *p++ = '\\';
            *p++ = '\\';
        } else {
            while (n--)
                *p++ = '\\';
        }
        *p++ = *s;
    }
    *p++ = '"';
    *out = p;
}

static void pe_build_cmdlines(TinycImage *img, const char *prog,
    int argc, char **argv)
{
    size_t len = strlen(prog) * 2 + 4;
    int i;
    char *a, *p;
    wchar_t *w;
    for (i = 1; i < argc; i++)
        len += strlen(argv[i]) * 2 + 4;
    a = tcc_malloc(len);
    p = a;
    pe_quote_arg(&p, prog);
    for (i = 1; i < argc; i++) {
        *p++ = ' ';
        pe_quote_arg(&p, argv[i]);
    }
    *p = 0;
    img->pe_cmdline_a = a;
    w = tcc_malloc((strlen(a) + 1) * sizeof(wchar_t));
    for (i = 0; a[i]; i++)
        w[i] = (unsigned char)a[i];
    w[i] = 0;
    img->pe_cmdline_w = w;
}

/* Parse one argument of a Windows command line with the Microsoft
   rules into *wp (the argument is written in place, NUL-terminated;
   *sp advances past it). Returns 1 if an argument was found, 0 at
   end of string. Backslashes are literal except before a quote:
   2n backslashes before a quote collapse to n and the quote
   delimits; 2n+1 collapse to n and the quote is literal. */
static int pe_parse_one_arg(const char **sp, char **wp)
{
    const char *s = *sp;
    char *w = *wp;
    int in_quotes = 0;
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == 0)
        return 0;
    for (;;) {
        int n, i;
        if (*s == 0)
            break;
        if (*s == ' ' || *s == '\t') {
            if (!in_quotes)
                break;
            *w++ = *s++;
            continue;
        }
        if (*s == '\\') {
            n = 0;
            while (*s == '\\')
                s++, n++;
            if (*s == '"') {
                for (i = 0; i < n / 2; i++)
                    *w++ = '\\';
                if (n % 2 == 0)
                    in_quotes = !in_quotes;
                else
                    *w++ = '"';
                s++;
            } else {
                for (i = 0; i < n; i++)
                    *w++ = '\\';
            }
            continue;
        }
        if (*s == '"') {
            in_quotes = !in_quotes;
            s++;
            continue;
        }
        *w++ = *s++;
    }
    *w++ = 0;
    *sp = s;
    *wp = w;
    return 1;
}

static void pe_free_parsed_argv(TinycImage *img)
{
    int i;
    if (img->pe_argv_w) {
        for (i = 0; i < img->pe_argc; i++)
            tcc_free(img->pe_argv_w[i]);
        tcc_free(img->pe_argv_w);
    }
    tcc_free(img->pe_argv_a);
    tcc_free(img->pe_argv_copy);
    img->pe_argv_w = NULL;
    img->pe_argv_a = NULL;
    img->pe_argv_copy = NULL;
    img->pe_argc = 0;
}

/* Parse this run's built command line (ANSI, widened for the wide
   variant) into the image's parsed argv, replacing any previous
   parse. The command line is built by pe_build_cmdlines, so it is
   well-formed: at least the quoted program name is present. */
static void pe_parse_cmdlines(TinycImage *img)
{
    const char *s;
    char *w;
    char **argv = NULL;
    int argc = 0, cap = 0, i;
    if (!img->pe_cmdline_a)
        return;
    pe_free_parsed_argv(img);
    img->pe_argv_copy = tcc_strdup(img->pe_cmdline_a);
    s = img->pe_argv_copy;
    w = img->pe_argv_copy;
    for (;;) {
        while (*s == ' ' || *s == '\t')
            s++;
        if (*s == 0)
            break;
        if (argc == cap) {
            cap = cap ? cap * 2 : 8;
            argv = tcc_realloc(argv, cap * sizeof(char*));
        }
        argv[argc++] = w;
        pe_parse_one_arg(&s, &w);
    }
    if (argv) {
        argv = tcc_realloc(argv, (argc + 1) * sizeof(char*));
        argv[argc] = NULL;
    }
    img->pe_argv_a = argv;
    img->pe_argc = argc;
    if (argc > 0) {
        img->pe_argv_w = tcc_malloc((argc + 1) * sizeof(wchar_t*));
        for (i = 0; i < argc; i++) {
            size_t n = strlen(argv[i]);
            size_t j;
            img->pe_argv_w[i] = tcc_malloc((n + 1) * sizeof(wchar_t));
            for (j = 0; j <= n; j++)
                img->pe_argv_w[i][j] = (unsigned char)argv[i][j];
        }
        img->pe_argv_w[argc] = NULL;
    }
}

static int pe_run(TinycImage *img, int mode, int argc, char **argv,
    TCCRunStatus *status)
{
    unsigned char *base = img->pe_base;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS*)
        (base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    if (mode == TCC_RUN_SUBPROCESS) {
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        char *cmdline;
        DWORD code = 0;
        if (!img->path)
            return tccload_error("'%s' was loaded from memory: "
                "subprocess runs of PE images need a backing file "
                "(the mirror transfer is wired to compiled states, "
                "not to loader images)", img->name);
        pe_build_cmdlines(img, img->path, argc, argv);
        cmdline = img->pe_cmdline_a;
        memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        if (!CreateProcessA(img->path, cmdline, NULL, NULL, TRUE, 0,
                NULL, NULL, &si, &pi))
            return tccload_error("cannot start '%s' as a process",
                img->path);
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        status->kind = TCC_RUN_EXITED;
        status->exit_code = (int)code;
        return 0;
    }
    if (nt->OptionalHeader.AddressOfEntryPoint == 0)
        return tccload_error("'%s' has no entry point", img->name);
    pe_build_cmdlines(img, img->path ? img->path : img->name,
        argc, argv);
    pe_parse_cmdlines(img);
    pe_call_tls_callbacks(img, DLL_PROCESS_ATTACH);
    img->pe_attached = 1;
    {
        /* the CRT entry point takes no arguments; it reads the
           command line (shimmed to this run's argv above) and ends
           by calling exit(), which the import binding pointed at
           the exit shim - so control returns through the setjmp
           below. An entry point that simply returns is reported
           with exit code 0. */
        TinycImage *saved = tccload_current;
        LPTOP_LEVEL_EXCEPTION_FILTER saved_filter = NULL;
        int code;
        tccload_current = img;
        img->running = 1;
        img->exit_code = 0;
        /* The guest entry installs its own unhandled-exception
           filter (crt1 _start); it points into this image, so it
           must not outlive the run - a later exception in the host
           would call into freed memory once the image is closed.
           Save the host's filter before the entry (there is no
           getter: installing NULL returns the previous one) and
           restore it after, on both the return and the exit-shim
           (longjmp) paths. */
        saved_filter = SetUnhandledExceptionFilter(NULL);
        SetUnhandledExceptionFilter(saved_filter);
        if (TCCLOAD_SETJMP(img->exit_jb) == 0) {
            void (*entry)(void) = (void (*)(void))
                (base + nt->OptionalHeader.AddressOfEntryPoint);
            entry();
            img->exit_code = 0;
        }
        SetUnhandledExceptionFilter(saved_filter);
        code = img->exit_code;
        img->running = 0;
        tccload_run_exit_regs(img, code);
        tccload_current = saved;
        status->kind = TCC_RUN_EXITED;
        status->exit_code = code;
        status->term_signal = 0;
    }
    return 0;
}

static void *pe_symbol(TinycImage *img, const char *name)
{
    unsigned char *base = img->pe_base;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS*)
        (base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir =
        &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    IMAGE_EXPORT_DIRECTORY *exp;
    DWORD i;
    if (dir->Size == 0)
        return NULL;
    exp = (IMAGE_EXPORT_DIRECTORY*)(base + dir->VirtualAddress);
    for (i = 0; i < exp->NumberOfNames; i++) {
        DWORD *names = (DWORD*)(base + exp->AddressOfNames);
        WORD *ords = (WORD*)(base + exp->AddressOfNameOrdinals);
        DWORD *funcs = (DWORD*)(base + exp->AddressOfFunctions);
        if (0 == strcmp((const char*)(base + names[i]), name))
            return base + funcs[ords[i]];
    }
    return NULL;
}

#endif /* _WIN32 */

/* ------------------------------------------------------------- */
/* public entry points */

LIBTCCAPI TinycImage *tinyc_image_load_file(const char *path)
{
    size_t size;
    unsigned char *data = tccload_read_file(path, &size);
    TinycImage *img;
    if (!data) {
        tccload_error("cannot read '%s'", path);
        return NULL;
    }
#if !defined(_WIN32) && defined(__ELF__)
    if (size >= SELFMAG && memcmp(data, ELFMAG, SELFMAG) == 0)
        img = elf_load(data, size, path, path);
    else
#endif
#if defined(_WIN32)
    if (size >= 2 && data[0] == 'M' && data[1] == 'Z')
        img = pe_load(data, size, path, path);
    else
#endif
    {
        tccload_error("'%s' is not an executable image format this "
            "host loads: the loader accepts ELF images on ELF hosts "
            "and PE images on Windows; Mach-O images are not "
            "supported", path);
        img = NULL;
    }
    tcc_free(data);
    return img;
}

LIBTCCAPI TinycImage *tinyc_image_load_memory(const void *data,
    unsigned long size, const char *name)
{
    if (!name)
        name = "<memory>";
#if !defined(_WIN32) && defined(__ELF__)
    if (size >= SELFMAG && memcmp(data, ELFMAG, SELFMAG) == 0)
        return elf_load((const unsigned char*)data, size, name, NULL);
#endif
#if defined(_WIN32)
    if (size >= 2 && ((const unsigned char*)data)[0] == 'M'
        && ((const unsigned char*)data)[1] == 'Z')
        return pe_load((const unsigned char*)data, size, name, NULL);
#endif
    tccload_error("the bytes for '%s' are not an executable image "
        "format this host loads: the loader accepts ELF images on "
        "ELF hosts and PE images on Windows; Mach-O images are not "
        "supported", name);
    return NULL;
}

LIBTCCAPI int tinyc_image_run(TinycImage *img, int mode, int argc,
    char **argv, TCCRunStatus *status)
{
    TCCRunStatus local_status;
    if (!img)
        return -1;
    if (!status)
        status = &local_status;
    status->kind = TCC_RUN_EXITED;
    status->exit_code = 0;
    status->term_signal = 0;
    if (mode != TCC_RUN_IN_PROCESS && mode != TCC_RUN_SUBPROCESS) {
        tccload_error("unknown run mode %d", mode);
        return -1;
    }
#if !defined(_WIN32) && defined(__ELF__)
    if (img->format == 1)
        return elf_run(img, mode, argc, argv, status);
#endif
#if defined(_WIN32)
    if (img->format == 2)
        return pe_run(img, mode, argc, argv, status);
#endif
    return tccload_error("'%s' cannot run on this host", img->name);
}

LIBTCCAPI void *tinyc_image_symbol(TinycImage *img, const char *name)
{
    if (!img)
        return NULL;
#if !defined(_WIN32) && defined(__ELF__)
    if (img->format == 1) {
        void *addr = elf_obj_export(img->main_obj, name);
        if (!addr && 0 == strcmp(name, "main"))
            addr = elf_file_symtab_main(img);
        return addr;
    }
#endif
#if defined(_WIN32)
    if (img->format == 2)
        return pe_symbol(img, name);
#endif
    return NULL;
}

LIBTCCAPI void tinyc_image_free(TinycImage *img)
{
    int i;
    if (!img)
        return;
#if !defined(_WIN32) && defined(__ELF__)
    if (img->format == 1 && img->all) {
        for (i = img->nb_all - 1; i >= 0; i--) {
            ElfObj *o = img->all[i];
            elf_run_finis(o);
            if (o->dlhandle) {
                dlclose(o->dlhandle);
            } else if (o->base) {
                munmap(o->base + o->map_lo, o->map_size);
            }
            tcc_free(o->name);
            tcc_free(o->dir);
            tcc_free(o->runpath);
            tcc_free(o->loads);
            tcc_free(o->deps);
            tcc_free(o);
        }
        tcc_free(img->all);
    }
#endif
#if defined(_WIN32)
    if (img->format == 2) {
        if (img->pe_base) {
            if (img->pe_attached)
                pe_call_tls_callbacks(img, DLL_PROCESS_DETACH);
            /* remove the function table while the mapping is
               still live: a registered table pointing at released
               memory would leave the host unwinder a dangling
               entry for this address range */
            if (img->pe_ftable)
                pe_unregister_function_table(img);
            VirtualFree(img->pe_base, 0, MEM_RELEASE);
        }
        for (i = 0; i < img->nb_pe_modules; i++)
            FreeLibrary(img->pe_modules[i]);
        tcc_free(img->pe_modules);
        tcc_free(img->pe_cmdline_a);
        tcc_free(img->pe_cmdline_w);
        pe_free_parsed_argv(img);
    }
#endif
    tcc_free(img->file_copy);
    tcc_free(img->exits);
    tcc_free(img->name);
    tcc_free(img->path);
    tcc_free(img);
}
