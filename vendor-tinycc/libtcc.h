#ifndef LIBTCC_H
#define LIBTCC_H

#ifndef LIBTCCAPI
# define LIBTCCAPI
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*****************************/
/* set custom allocator for all allocations (optional), NULL for default. */
typedef void *TCCReallocFunc(void *ptr, unsigned long size);
LIBTCCAPI void tcc_set_realloc(TCCReallocFunc *my_realloc);

/*****************************/
typedef struct TCCState TCCState;

/* create a new TCC compilation context */
LIBTCCAPI TCCState *tcc_new(void);

/* free a TCC compilation context */
LIBTCCAPI void tcc_delete(TCCState *s);

/* set CONFIG_TCCDIR at runtime */
LIBTCCAPI void tcc_set_lib_path(TCCState *s, const char *path);

/* set error/warning callback (optional) */
typedef void TCCErrorFunc(void *opaque, const char *msg);
LIBTCCAPI void tcc_set_error_func(TCCState *s, void *error_opaque, TCCErrorFunc *error_func);

/* Service image provider for cpu-only (none) targets (optional).
   When a program references the service surface and the target's
   service image (service-<arch>-none.img) is not found in any
   library path, the link asks the provider, if one is registered,
   to make the image available: the provider returns the path of
   a file holding the image (the string stays valid until the
   provider is called again) and the image is copied from there
   beside the output, exactly as if it had been found in a library
   path. Returning NULL keeps the named error. The provider is
   process-wide and registered once by the embedding layer; the
   standalone compiler registers none, so its behaviour is
   unchanged. */
typedef const char *TCCSvcImageFunc(void *opaque, const char *imgname);
LIBTCCAPI void tcc_set_svc_image_provider(void *opaque, TCCSvcImageFunc *func);

/* set options as from command line (multiple supported) */
LIBTCCAPI int tcc_set_options(TCCState *s, const char *str);

/*****************************/
/* preprocessor */

/* add include path */
LIBTCCAPI int tcc_add_include_path(TCCState *s, const char *pathname);

/* add in system include path */
LIBTCCAPI int tcc_add_sysinclude_path(TCCState *s, const char *pathname);

/* define preprocessor symbol 'sym'. value can be NULL, sym can be "sym=val" */
LIBTCCAPI void tcc_define_symbol(TCCState *s, const char *sym, const char *value);

/* undefine preprocess symbol 'sym' */
LIBTCCAPI void tcc_undefine_symbol(TCCState *s, const char *sym);

/*****************************/
/* compiling */

/* add a file (C file, dll, object, library, ld script). Return -1 if error. */
LIBTCCAPI int tcc_add_file(TCCState *s, const char *filename);

/* compile a string containing a C source. Return -1 if error. */
LIBTCCAPI int tcc_compile_string(TCCState *s, const char *buf);

/* Tip: to have more specific errors/warnings from tcc_compile_string(),
   you can prefix the string with "#line <num> \"<filename>\"\n" */

/*****************************/
/* linking commands */

/* set output type. MUST BE CALLED before any compilation */
LIBTCCAPI int tcc_set_output_type(TCCState *s, int output_type);
#define TCC_OUTPUT_MEMORY   1 /* output will be run in memory */
#define TCC_OUTPUT_EXE      2 /* executable file */
#define TCC_OUTPUT_DLL      4 /* dynamic library */
#define TCC_OUTPUT_OBJ      3 /* object file */
#define TCC_OUTPUT_PREPROCESS 5 /* only preprocess */

/* equivalent to -Lpath option */
LIBTCCAPI int tcc_add_library_path(TCCState *s, const char *pathname);

/* the library name is the same as the argument of the '-l' option */
LIBTCCAPI int tcc_add_library(TCCState *s, const char *libraryname);

/* add a symbol to the compiled program */
LIBTCCAPI int tcc_add_symbol(TCCState *s, const char *name, const void *val);

/* output an executable, library or object file. DO NOT call
   tcc_relocate() before. */
LIBTCCAPI int tcc_output_file(TCCState *s, const char *filename);

/* link and run main() function and return its value. DO NOT call
   tcc_relocate() before. */
LIBTCCAPI int tcc_run(TCCState *s, int argc, char **argv);

/*****************************/
/* run with an execution mode */

/* The program runs in the current process. This is exactly what
   tcc_run() does: the program shares the host's address space, its
   exit() is caught and reported as a return value, and a crash
   takes the host down with it. */
#define TCC_RUN_IN_PROCESS 0
/* The program runs in a child process: it is isolated from the
   host, so its exit status - including death by signal on POSIX -
   is reported through TCCRunStatus instead of taking the host
   down. Both modes run with the host's credentials and are not a
   security sandbox. */
#define TCC_RUN_SUBPROCESS 1

#define TCC_RUN_EXITED   0 /* the program exited with exit_code */
#define TCC_RUN_SIGNALED 1 /* the program was killed by term_signal */

typedef struct TCCRunStatus {
    int kind;        /* TCC_RUN_EXITED or TCC_RUN_SIGNALED */
    int exit_code;   /* valid when kind == TCC_RUN_EXITED */
    int term_signal; /* valid when kind == TCC_RUN_SIGNALED */
} TCCRunStatus;

/* Like tcc_run(), with the execution mode selected by 'mode'
   (TCC_RUN_IN_PROCESS or TCC_RUN_SUBPROCESS). For
   TCC_RUN_SUBPROCESS the termination status is stored in 'status'
   (which may be NULL). Returns 0 when the program was launched and
   'status' was filled, -1 when it could not be launched.
   On POSIX the subprocess child first resets the synchronous
   fault signals (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT,
   SIGSYS, SIGTRAP) to their default disposition, so a guest fault
   is reported with the signal that actually killed it even when
   the host process installed its own handlers for them.
   DO NOT call tcc_relocate() before. */
LIBTCCAPI int tcc_run_mode(TCCState *s, int mode, int argc, char **argv,
    TCCRunStatus *status);

/*****************************/
/* user-mode loader for executable files (ELF on ELF hosts,
   PE on Windows hosts). The loader maps the image into memory
   itself - segments/sections, relocations, imports, initializers -
   and runs it without the system loader and without a file having
   to be executed from disk. Only position-independent images are
   supported (ET_DYN executables and shared libraries with a main
   entry convention, resp. PE images with a relocation directory).
   DT_NEEDED dependencies are loaded recursively when they are
   found next to the image (or in its runpath); other dependencies
   are taken from the host process. In-process runs share the
   host's address space (a crash takes the host down; the image's
   exit() is intercepted and reported). Subprocess runs execute in
   a child process and report the full termination status.
   Guest TLS is not supported: a manually loaded module is not
   registered with the system dynamic linker, so no TLS block can
   be allocated for it - ELF images that need one are rejected at
   load time with an error naming the TLS relocation, and PE
   images get their TLS callbacks but no loader-allocated TLS
   storage (their template data is not copied). TLS the guest
   reaches through the host libc's own functions (errno and the
   like) is unaffected. In-process runs are serialized by the
   loader's single current-image slot: a process must not run two
   images in-process at the same time; subprocess runs have no
   such restriction. */

typedef struct TinycImage TinycImage;

/* Load an executable image from a file. Returns NULL on error;
   tinyc_image_last_error() describes the failure. */
LIBTCCAPI TinycImage *tinyc_image_load_file(const char *path);

/* Load an executable image from memory. 'name' is used in error
   messages and as the image's directory anchor is unavailable, so
   dependencies resolve against the current directory and the
   host process only. */
LIBTCCAPI TinycImage *tinyc_image_load_memory(const void *data,
    unsigned long size, const char *name);

/* Run the loaded image's entry (its exported main, or the PE entry
   point) with the given mode (TCC_RUN_IN_PROCESS /
   TCC_RUN_SUBPROCESS). Same return and status contract as
   tcc_run_mode(). */
LIBTCCAPI int tinyc_image_run(TinycImage *img, int mode, int argc,
    char **argv, TCCRunStatus *status);

/* Address of an exported symbol of the image, or NULL. */
LIBTCCAPI void *tinyc_image_symbol(TinycImage *img, const char *name);

/* Run the image's finalizers and unmap it. */
LIBTCCAPI void tinyc_image_free(TinycImage *img);

/* Most recent loader error on this thread, as a static string. */
LIBTCCAPI const char *tinyc_image_last_error(void);

/* Mirror-transfer child hook for Windows subprocess runs of states
   that registered host symbols (tcc_run_mode): the child process
   is a fresh instance of the host program itself, relaunched
   suspended with its own command line unchanged and the relocated
   image in a shared memory section; the handshake travels in the
   TINYC_MIRROR_CHILD environment variable, never in argv. The
   hook is called at the end of tinyc_init, so a host that loads
   the library and initializes it - as every package does - takes
   over without calling anything else; a C host may also call it
   first thing in main(). It returns 0 when the process is not a
   mirror child, and does not return when it is - the child runs
   the transferred image and exits with its status. The argc/argv
   parameters are ignored. On non-Windows hosts it always returns
   0: subprocess runs there fork, which needs no host cooperation. */
LIBTCCAPI int tinyc_mirror_child_check(int argc, char **argv);

/* do all relocations (needed before using tcc_get_symbol()) */
LIBTCCAPI int tcc_relocate(TCCState *s1);

/* return symbol value or NULL if not found */
LIBTCCAPI void *tcc_get_symbol(TCCState *s, const char *name);

/* list all (global) symbols and their values via 'symbol_cb()' */
LIBTCCAPI void tcc_list_symbols(TCCState *s, void *ctx,
    void (*symbol_cb)(void *ctx, const char *name, const void *val));

/* experimental/advanced section (see libtcc_test_mt.c for an example) */

/* catch runtime exceptions (optionally limit backtraces at top_func),
   when using tcc_set_options("-bt") and when not using tcc_run() */
LIBTCCAPI void *_tcc_setjmp(TCCState *s1, void *jmp_buf, void *top_func, void *longjmp);
#define tcc_setjmp(s1,jb,f) setjmp(_tcc_setjmp(s1, jb, f, longjmp))

/* custom error printer for runtime exceptions. Returning 0 stops backtrace */
typedef int TCCBtFunc(void *udata, void *pc, const char *file, int line, const char* func, const char *msg);
LIBTCCAPI void tcc_set_backtrace_func(TCCState *s1, void* userdata, TCCBtFunc*);

#ifdef __cplusplus
}
#endif

#endif
