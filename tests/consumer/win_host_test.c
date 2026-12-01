/*
 * win_host_test.c - Windows diagnostic host for the dual-form EXE.
 *
 * This is a body-level diagnostic, not a package test: it loads the
 * dual-form tinyc.exe with LoadLibrary, resolves the exported entry
 * points, and exercises both library-mode paths end to end:
 *   1. tinyc_init() after the load (an EXE gets no DllMain call, so
 *      initialization is the host's job - design doc 3.2);
 *   2. tinyc_main --version, then tinyc_main compiling a hello.c to
 *      a real .exe next to the dual-form file (its tcc dir resolves
 *      from its own location), which is then executed and its stdout
 *      checked;
 *   3. the tcc_* API compiling a self-contained program in memory
 *      and running it (expected exit code 42).
 *
 * Build (MinGW):  gcc -O2 -o win_host_test.exe win_host_test.c
 * Usage:          win_host_test.exe <path-to-dual-form-tinyc.exe>
 * Exit code 0 and a final "WIN HOST TEST: PASS" line on success.
 * Exit codes: 0 pass, 1 a check failed, 2 usage, 125 a mirror
 * child whose argv carried the handshake flag or whose takeover
 * did not happen, 126 the mirror child could not load the
 * library. This program never returns 127:
 * 127 is the code the library's subprocess paths use when a run
 * returns an error (the mirror child exits 127 when its guest run
 * returns < 0). A 127 from this binary therefore means the process
 * died inside native code before main could return, and the markers
 * file names the step that was in flight (CI run 46552018404:
 * 31 checks passed, then exit 127 with no "done" marker - the
 * loader's in-process run died in the C library longjmp's unwind
 * through the guest image, fixed by the builtin pair in tccload.c).
 *
 * Diagnostics: stdout is unbuffered, and before every step a marker
 * line is appended to win_host_test.markers in the working directory
 * (open/write/close per marker, so the file survives a crash of this
 * process). The last marker names the step that was in flight.
 *
 * Before any call into the image, the test appends the resolved
 * address of each export it is about to use (and its offset from
 * the module base) to the markers file, together with the address
 * it computes for tinyc_ping by walking the loaded image's export
 * directory itself, and the VirtualQuery state of the tinyc_ping
 * address.
 *
 * The calls then run in the host contract's order. First
 * tinyc_noop - an exported function with an empty body: if that
 * call dies, the fault is in the transfer into the image. Then the
 * test reads the loaded image's IAT slot for GetProcAddress
 * (found by walking its import directory) into the markers file,
 * calls tinyc_init - the first call a host is contracted to make,
 * which binds the image's import table itself - and reads the
 * slot again: after, it must hold the real GetProcAddress
 * address, checked against this process's own GetProcAddress
 * result. Finally tinyc_ping, whose
 * whole body is one file append inside the loaded image, proves
 * the post-init path end to end.
 *
 * A vectored exception handler is armed for the whole test. It
 * appends every exception's code and fault address to
 * win_host_test.markers: with the RVA relative to the loaded
 * module when the address falls inside it, and with the
 * VirtualQuery allocation base and offset from it otherwise -
 * the offset form is what identifies a fault inside a tcc_run
 * guest's run memory. For an access violation it also appends
 * the access kind and the data address. Fatal codes then exit
 * with 0xE1; any other code is only recorded and passed on to
 * the normal handlers. An unhandled-exception filter is the
 * backstop: if an exception still escapes, it repeats the
 * record with an uef: prefix and exits with 0xE2.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

typedef int (*ping_fn)(void);
typedef int (*init_fn)(void);
typedef int (*main_fn)(int, char **);
typedef void *(*new_fn)(void);
typedef void (*del_fn)(void *);
typedef int (*compile_fn)(void *, const char *);
typedef int (*outtype_fn)(void *, int);
typedef int (*reloc_fn)(void *, void *);
typedef int (*run_fn)(void *, int, char **);
typedef void (*setlib_fn)(void *, const char *);
typedef int (*addsym_fn)(void *, const char *, const void *);
typedef int (*mirror_check_fn)(int, char **);

/* TCCRunStatus from libtcc.h, and the run-mode values. */
typedef struct TCCRunStatus {
    int kind;
    int exit_code;
    int term_signal;
} TCCRunStatus;
typedef int (*run_mode_fn)(void *, int, int, char **, TCCRunStatus *);
typedef void *(*img_load_fn)(const char *);
typedef void *(*img_load_mem_fn)(const void *, unsigned long, const char *);
typedef int (*img_run_fn)(void *, int, int, char **, TCCRunStatus *);
typedef void *(*img_sym_fn)(void *, const char *);
typedef void (*img_free_fn)(void *);
typedef const char *(*img_err_fn)(void);

#define TCC_RUN_IN_PROCESS 0
#define TCC_RUN_SUBPROCESS 1

/* Host function handed to a compiled program through tcc_add_symbol
 * for the mirror-transfer test: its address lives in this harness's
 * own module, so the mirror translation can express it as a module
 * offset and rebuild it in the relaunched child. */
static int host_triple(int x) { return x * 3; }

/* TCC_OUTPUT_MEMORY, as defined in libtcc.h. The value matters on
 * the PE path: tcc_set_output_type must select it before compiling,
 * or pe_add_runtime links the run as a file executable (PE_EXE
 * instead of PE_RUN) and pe_build_imports leaves hint/name RVAs in
 * the guest's IAT slots instead of resolving them through
 * GetProcAddress - the first imported call in the guest then jumps
 * through an RVA and faults. */
#define TCC_OUTPUT_MEMORY 1
#define TCC_OUTPUT_EXE 2

static int failures = 0;
static void check(int ok, const char *what)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static void mark(const char *step_name)
{
    FILE *f = fopen("win_host_test.markers", "ab");
    if (f) {
        fprintf(f, "%s\n", step_name);
        fclose(f);
    }
}

/* Marker append with plain Win32 calls only (no CRT stdio): the
 * exception handler below runs while the process is in an unknown
 * state and uses this, never mark(). */
static void mark_line(const char *line)
{
    HANDLE h = CreateFileA("win_host_test.markers", FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD written;
    int len = 0;
    if (h == INVALID_HANDLE_VALUE)
        return;
    while (line[len])
        len++;
    WriteFile(h, line, (DWORD)len, &written, NULL);
    WriteFile(h, "\n", 1, &written, NULL);
    CloseHandle(h);
}

/* Current size of the markers file, and whether a line appears
 * in it at or after a recorded offset. The mirror child appends
 * its argv-clean mark to the same file from the shared working
 * directory; the parent side of the mirror test reads the tail
 * past the offset it recorded before the run, so marks from
 * earlier runs cannot satisfy the check. */
static long markers_size(void)
{
    FILE *f = fopen("win_host_test.markers", "rb");
    long n = 0;
    if (f) {
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fclose(f);
    }
    return n;
}

static int markers_since(long off, const char *needle)
{
    static char buf[65536];
    FILE *f = fopen("win_host_test.markers", "rb");
    size_t n;
    if (!f)
        return 0;
    fseek(f, off, SEEK_SET);
    n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    return strstr(buf, needle) != NULL;
}

struct linebuf { char buf[384]; int len; };

static void lb_puts(struct linebuf *lb, const char *s)
{
    while (*s && lb->len < (int)sizeof(lb->buf) - 1)
        lb->buf[lb->len++] = *s++;
    lb->buf[lb->len] = 0;
}

static void lb_hex(struct linebuf *lb, unsigned long long v)
{
    static const char digits[] = "0123456789abcdef";
    char tmp[19];
    int i;
    tmp[0] = '0'; tmp[1] = 'x';
    for (i = 0; i < 16; i++)
        tmp[2 + i] = digits[(v >> (60 - 4 * i)) & 0xf];
    tmp[18] = 0;
    lb_puts(lb, tmp);
}

static void lb_code(struct linebuf *lb, unsigned long v)
{
    static const char digits[] = "0123456789abcdef";
    char tmp[11];
    int i;
    tmp[0] = '0'; tmp[1] = 'x';
    for (i = 0; i < 8; i++)
        tmp[2 + i] = digits[(v >> (28 - 4 * i)) & 0xf];
    tmp[10] = 0;
    lb_puts(lb, tmp);
}

static HMODULE g_target;           /* base of the loaded dual-form EXE */
static volatile LONG g_veh_armed;  /* log-and-exit only while nonzero */

/* Append "ptr:<name>=<value> diff=<value-base>" for a resolved
 * export address. The raw value is the point: a resolved address
 * that lost the module base is visible here before any call. */
static void log_ptr(const char *name, const void *p)
{
    struct linebuf lb;
    lb.len = 0; lb.buf[0] = 0;
    lb_puts(&lb, "ptr:");
    lb_puts(&lb, name);
    lb_puts(&lb, "=");
    lb_hex(&lb, (unsigned long long)(uintptr_t)p);
    lb_puts(&lb, " diff=");
    lb_hex(&lb, (unsigned long long)((const unsigned char *)p
                                     - (const unsigned char *)g_target));
    mark_line(lb.buf);
}

/* The address GetProcAddress should return for `name`, computed by
 * walking the loaded image's export directory directly (name table
 * -> ordinal -> export address table). Logged next to the
 * GetProcAddress result so the two can be compared. */
static void *manual_export(HMODULE h, const char *name)
{
    const unsigned char *base = (const unsigned char *)h;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt;
    IMAGE_DATA_DIRECTORY *dir;
    IMAGE_EXPORT_DIRECTORY *exp;
    DWORD *names, *addrs, i;
    WORD *ords;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return NULL;
    nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return NULL;
    dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dir->VirtualAddress)
        return NULL;
    exp = (IMAGE_EXPORT_DIRECTORY *)(base + dir->VirtualAddress);
    names = (DWORD *)(base + exp->AddressOfNames);
    ords = (WORD *)(base + exp->AddressOfNameOrdinals);
    addrs = (DWORD *)(base + exp->AddressOfFunctions);
    for (i = 0; i < exp->NumberOfNames; i++) {
        const char *n = (const char *)(base + names[i]);
        if (strcmp(n, name) == 0)
            return (void *)(base + addrs[ords[i]]);
    }
    return NULL;
}

/* Address of the IAT slot through which the loaded image calls
 * dll_name!func_name, found by walking the image's import
 * directory: the descriptor by DLL name, then the lookup-table
 * entry whose import-by-name string matches; the slot is the
 * parallel entry in the first-thunk table. NULL when not found. */
static uintptr_t *find_iat_slot(HMODULE h, const char *dll_name,
                                const char *func_name)
{
    const unsigned char *base = (const unsigned char *)h;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt;
    IMAGE_IMPORT_DESCRIPTOR *desc;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return NULL;
    nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return NULL;
    if (!nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]
            .VirtualAddress)
        return NULL;
    desc = (IMAGE_IMPORT_DESCRIPTOR *)(base + nt->OptionalHeader
        .DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; desc->Name; desc++) {
        const char *name = (const char *)(base + desc->Name);
        IMAGE_THUNK_DATA *ilt, *iat;
        int i;
        if (_stricmp(name, dll_name) != 0)
            continue;
        ilt = (IMAGE_THUNK_DATA *)(base + (desc->OriginalFirstThunk
                                           ? desc->OriginalFirstThunk
                                           : desc->FirstThunk));
        iat = (IMAGE_THUNK_DATA *)(base + desc->FirstThunk);
        for (i = 0; ilt[i].u1.AddressOfData; i++) {
            const IMAGE_IMPORT_BY_NAME *by;
            if (IMAGE_SNAP_BY_ORDINAL(ilt[i].u1.Ordinal))
                continue;
            by = (const IMAGE_IMPORT_BY_NAME *)(base
                                                + ilt[i].u1.AddressOfData);
            if (strcmp((const char *)by->Name, func_name) == 0)
                return (uintptr_t *)&iat[i].u1.Function;
        }
        return NULL;
    }
    return NULL;
}

/* Append "iat:GetProcAddress:<label>=<slot content>" to the markers
 * file. Read before tinyc_init, the slot shows whatever the load
 * left in it; read after, the address tinyc_init's self-binding
 * pass wrote into it. The slot measured is GetProcAddress: the
 * image imports it (libtcc resolves loaded DLL symbols through
 * it), while CreateFileA is not imported at all - nothing in the
 * image calls it through the IAT since the markers in tinyc_win.c
 * switched to resolved pointers. */
static void log_iat_slot(const char *label, const uintptr_t *slot)
{
    struct linebuf lb;
    lb.len = 0; lb.buf[0] = 0;
    lb_puts(&lb, "iat:GetProcAddress:");
    lb_puts(&lb, label);
    lb_puts(&lb, "=");
    if (slot)
        lb_hex(&lb, (unsigned long long)*slot);
    else
        lb_puts(&lb, "not-found");
    mark_line(lb.buf);
}

/* RVA of an address inside the loaded module, or 0 when outside it
 * (module size from its in-memory PE headers). */
static unsigned long long module_rva(const void *addr)
{
    const unsigned char *base = (const unsigned char *)g_target;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt;
    unsigned long long off;
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE)
        return 0;
    nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return 0;
    off = (unsigned long long)((const unsigned char *)addr - base);
    return off < nt->OptionalHeader.SizeOfImage ? off : 0;
}

/* Record one exception in the markers file: code, fault address,
 * its RVA when it falls inside the loaded module, and its
 * VirtualQuery allocation base + offset otherwise (a tcc_run
 * guest's run memory is one VirtualAlloc region, so the offset
 * locates the fault inside the guest image). For an access
 * violation, a second line carries the access kind and the data
 * address. Plain Win32 calls only, via mark_line. */
static void log_exception(const char *prefix, EXCEPTION_RECORD *rec)
{
    struct linebuf lb;
    unsigned long long addr, rva;
    MEMORY_BASIC_INFORMATION mbi;
    addr = (unsigned long long)(uintptr_t)rec->ExceptionAddress;
    rva = module_rva(rec->ExceptionAddress);
    lb.len = 0; lb.buf[0] = 0;
    lb_puts(&lb, prefix);
    lb_puts(&lb, " exception code=");
    lb_code(&lb, (unsigned long)rec->ExceptionCode);
    lb_puts(&lb, " address=");
    lb_hex(&lb, addr);
    if (rva) {
        lb_puts(&lb, " rva=");
        lb_hex(&lb, rva);
    } else {
        lb_puts(&lb, " rva=outside-module");
    }
    if (VirtualQuery(rec->ExceptionAddress, &mbi, sizeof mbi)) {
        lb_puts(&lb, " alloc=");
        lb_hex(&lb, (unsigned long long)(uintptr_t)mbi.AllocationBase);
        lb_puts(&lb, " off=");
        lb_hex(&lb, addr
                - (unsigned long long)(uintptr_t)mbi.AllocationBase);
    }
    mark_line(lb.buf);
    if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION
        && rec->NumberParameters >= 2) {
        unsigned long long data = (unsigned long long)rec->ExceptionInformation[1];
        unsigned long long drva = module_rva((const void *)(uintptr_t)data);
        lb.len = 0; lb.buf[0] = 0;
        lb_puts(&lb, prefix);
        lb_puts(&lb, " access violation access=");
        lb_puts(&lb, rec->ExceptionInformation[0] == 0 ? "read"
                : rec->ExceptionInformation[0] == 1 ? "write" : "execute");
        lb_puts(&lb, " data=");
        lb_hex(&lb, data);
        if (drva) {
            lb_puts(&lb, " data_rva=");
            lb_hex(&lb, drva);
        }
        mark_line(lb.buf);
    }
}

static LONG WINAPI veh_handler(EXCEPTION_POINTERS *ep)
{
    EXCEPTION_RECORD *rec;
    if (!g_veh_armed)
        return EXCEPTION_CONTINUE_SEARCH;
    rec = ep->ExceptionRecord;
    log_exception("veh:", rec);
    switch (rec->ExceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case 0xC0000374: /* STATUS_HEAP_CORRUPTION */
    case 0xC0000409: /* STATUS_STACK_BUFFER_OVERRUN (fastfail) */
        ExitProcess(0xE1);
    }
    /* Anything else is only a record: leave the exception to the
     * handlers that would normally see it. */
    return EXCEPTION_CONTINUE_SEARCH;
}

/* Backstop for an exception no handler claims: same record with
 * an uef: prefix, then a distinctive exit code. */
static LONG WINAPI uef_handler(EXCEPTION_POINTERS *ep)
{
    log_exception("uef:", ep->ExceptionRecord);
    ExitProcess(0xE2);
    return EXCEPTION_EXECUTE_HANDLER; /* not reached */
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    /* Mirror-transfer child: when a subprocess run with host
     * symbols relaunches this program, the handshake is the
     * TINYC_MIRROR_CHILD environment variable and argv is this
     * program's own invocation, unchanged. Hand control to the
     * library before anything else, the way a package host does:
     * load it and call tinyc_init - the takeover runs at the end
     * of that call - then the child hook explicitly. Neither
     * returns in a mirror child; if both do, the takeover failed
     * and this process must not fall through to the test body -
     * its argv is a test invocation, and running the suite here
     * would recurse. The library path comes from the environment
     * (TINYC_EXE_PATH, set by the parent side of this test before
     * the mirror run) because the child's argv carries only the
     * original invocation. A host that links the library into its
     * own binary calls the hook directly.
     * The scan first pins the handshake's shape: the mirror
     * marker must not appear in argv. A runtime host (JVM, Node,
     * CPython) parses argv itself and dies on an unknown flag
     * before any user code runs - which is what the old argv
     * handshake did to it. */
    if (getenv("TINYC_MIRROR_CHILD")) {
        int i;
        const char *lib;
        HMODULE hh;
        init_fn p_init;
        mirror_check_fn p_check;
        for (i = 0; i < argc; i++) {
            if (0 == strcmp(argv[i], "--tinyc-mirror-child")) {
                fprintf(stderr, "mirror child: handshake flag "
                    "found in argv\n");
                return 125;
            }
        }
        mark_line("mirror-child:argv-clean");
        lib = getenv("TINYC_EXE_PATH");
        hh = lib ? LoadLibraryA(lib) : NULL;
        p_init = hh
            ? (init_fn)(void *)GetProcAddress(hh, "tinyc_init")
            : NULL;
        p_check = hh
            ? (mirror_check_fn)(void *)GetProcAddress(hh, "tinyc_mirror_child_check")
            : NULL;
        if (!p_init || !p_check) {
            fprintf(stderr, "mirror child: cannot load the library\n");
            return 126;
        }
        p_init();
        p_check(argc, argv);
        fprintf(stderr, "mirror child: takeover did not happen\n");
        return 125;
    }
    if (argc < 2) {
        fprintf(stderr, "usage: win_host_test.exe <tinyc.exe>\n");
        return 2;
    }
    const char *exe = argv[1];

    AddVectoredExceptionHandler(1, veh_handler);
    SetUnhandledExceptionFilter(uef_handler);
    /* Armed for the whole test, not just the first calls into the
     * image: every step below is under diagnosis, and a fatal
     * exception in any of them - the tcc_run call included - must
     * leave its record in the markers file. */
    g_veh_armed = 1;

    mark("loadlibrary:begin");
    HMODULE h = LoadLibraryA(exe);
    mark("loadlibrary:done");
    check(h != NULL, "LoadLibrary of the dual-form EXE");
    if (!h) {
        fprintf(stderr, "LoadLibrary error: %lu\n", (unsigned long)GetLastError());
        return 1;
    }
    g_target = h;
    {
        struct linebuf lb;
        lb.len = 0; lb.buf[0] = 0;
        lb_puts(&lb, "module:base=");
        lb_hex(&lb, (unsigned long long)(uintptr_t)h);
        mark_line(lb.buf);
    }

    mark("getprocaddress:begin");
    ping_fn p_noop = (ping_fn)(void *)GetProcAddress(h, "tinyc_noop");
    ping_fn p_ping = (ping_fn)(void *)GetProcAddress(h, "tinyc_ping");
    init_fn p_init = (init_fn)(void *)GetProcAddress(h, "tinyc_init");
    main_fn p_main = (main_fn)(void *)GetProcAddress(h, "tinyc_main");
    new_fn p_new = (new_fn)(void *)GetProcAddress(h, "tcc_new");
    del_fn p_del = (del_fn)(void *)GetProcAddress(h, "tcc_delete");
    compile_fn p_compile = (compile_fn)(void *)GetProcAddress(h, "tcc_compile_string");
    outtype_fn p_outtype = (outtype_fn)(void *)GetProcAddress(h, "tcc_set_output_type");
    reloc_fn p_reloc = (reloc_fn)(void *)GetProcAddress(h, "tcc_relocate");
    run_fn p_run = (run_fn)(void *)GetProcAddress(h, "tcc_run");
    mark("getprocaddress:done");
    check(p_noop && p_ping && p_init && p_main && p_new && p_del && p_compile && p_outtype && p_reloc && p_run,
          "exports resolve: tinyc_noop, tinyc_ping, tinyc_init, tinyc_main, tcc_* API");
    if (failures) return 1;

    /* Resolved addresses, logged before any call into the image:
     * the GetProcAddress results, the export-directory walk's own
     * computation for tinyc_ping, and the memory state at the
     * tinyc_ping address. */
    log_ptr("tinyc_noop", (const void *)p_noop);
    log_ptr("tinyc_ping", (const void *)p_ping);
    log_ptr("eat:tinyc_ping", manual_export(h, "tinyc_ping"));
    log_ptr("tinyc_init", (const void *)p_init);
    log_ptr("tinyc_main", (const void *)p_main);
    log_ptr("tcc_new", (const void *)p_new);
    {
        MEMORY_BASIC_INFORMATION mbi;
        struct linebuf lb;
        SIZE_T n = VirtualQuery((const void *)p_ping, &mbi, sizeof mbi);
        lb.len = 0; lb.buf[0] = 0;
        lb_puts(&lb, "vq:tinyc_ping");
        if (n) {
            lb_puts(&lb, " state=");
            lb_hex(&lb, (unsigned long long)mbi.State);
            lb_puts(&lb, " protect=");
            lb_hex(&lb, (unsigned long long)mbi.Protect);
            lb_puts(&lb, " allocbase=");
            lb_hex(&lb, (unsigned long long)(uintptr_t)mbi.AllocationBase);
        } else {
            lb_puts(&lb, " query-failed");
        }
        mark_line(lb.buf);
    }

    mark("tinyc_noop:begin");
    check(p_noop() == 0, "tinyc_noop() returns 0");
    mark("tinyc_noop:done");

    /* The image's GetProcAddress IAT slot, read around tinyc_init:
     * whatever the load left in it before, the real address after -
     * the direct evidence of the self-binding in the artifacts. */
    {
        uintptr_t *gpa_slot =
            find_iat_slot(h, "kernel32.dll", "GetProcAddress");
        HMODULE k32;
        FARPROC real_gpa = NULL;
        log_iat_slot("before", gpa_slot);

        mark("tinyc_init:begin");
        check(p_init() == 0, "tinyc_init() returns 0");
        mark("tinyc_init:done");

        log_iat_slot("after", gpa_slot);
        k32 = GetModuleHandleA("kernel32.dll");
        if (k32)
            real_gpa = GetProcAddress(k32, "GetProcAddress");
        check(gpa_slot && real_gpa
              && *gpa_slot == (uintptr_t)real_gpa,
              "GetProcAddress IAT slot holds the real address after tinyc_init");
    }

    mark("tinyc_ping:begin");
    check(p_ping() == 0, "tinyc_ping() returns 0");
    mark("tinyc_ping:done");

    {
        char a0[] = "tinyc", a1[] = "--version";
        char *args[] = { a0, a1, NULL };
        mark("tinyc_main_version:begin");
        check(p_main(2, args) == 0, "tinyc_main --version returns 0");
        mark("tinyc_main_version:done");
    }

    /* tinyc_main compiles hello.c to an exe; run it and check stdout.
     * The output exe lands next to this test binary (cwd). */
    {
        const char *src =
            "#include <stdio.h>\n"
            "int main(void) { printf(\"hello from tinyc\\n\"); return 0; }\n";
        FILE *f = fopen("win_hello.c", "wb");
        fputs(src, f);
        fclose(f);
        char a0[] = "tinyc", a1[] = "win_hello.c", a2[] = "-o", a3[] = "win_hello.exe";
        char *args[] = { a0, a1, a2, a3, NULL };
        mark("tinyc_main_compile:begin");
        check(p_main(4, args) == 0, "tinyc_main compiles hello.c to win_hello.exe");
        mark("tinyc_main_compile:done");
        mark("hello_run:begin");
        int rc = system("win_hello.exe > win_hello.out 2>&1");
        mark("hello_run:done");
        check(rc == 0, "compiled hello.exe runs with exit code 0");
        char buf[128] = { 0 };
        f = fopen("win_hello.out", "rb");
        if (f) { size_t n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose(f); }
        check(strstr(buf, "hello from tinyc") != NULL,
              "compiled hello.exe prints the expected line");
    }

    /* tcc_* API: compile in memory and run; no external symbols, so
     * no library path is needed. The output type is set to
     * TCC_OUTPUT_MEMORY before compiling, as libtcc.h requires.
     * relocate and run get separate states: tcc_run relocates its
     * state itself, and a state must not be relocated twice - the
     * second link pass would redefine the linker symbols (_etext
     * and friends, __stop_<section>) the first pass already set. */
    {
        mark("tcc_api:begin");
        void *s = p_new();
        check(s != NULL, "tcc_new returns a state");
        if (s) {
            p_outtype(s, TCC_OUTPUT_MEMORY);
            int rc = p_compile(s, "int main(void) { return 42; }");
            check(rc == 0, "tcc_compile_string succeeds");
            if (rc == 0) {
                mark("tcc_relocate:begin");
                check(p_reloc(s, (void *)(intptr_t)-1) == 0, "tcc_relocate succeeds");
                mark("tcc_relocate:done");
            }
            p_del(s);
        }
        s = p_new();
        if (s) {
            p_outtype(s, TCC_OUTPUT_MEMORY);
            int rc = p_compile(s, "int main(void) { return 42; }");
            check(rc == 0, "tcc_compile_string succeeds");
            if (rc == 0) {
                mark("tcc_run:begin");
                check(p_run(s, 0, NULL) == 42, "tcc_run returns the program's 42");
                mark("tcc_run:done");
            }
            p_del(s);
        }
        mark("tcc_api:done");
    }

    /* Round 34: run modes (tcc_run_mode) and the user-mode loader
     * (tinyc_image_*). The states get the library's own directory
     * as lib path ({B} base: it holds lib/ and include/). */
    {
        mark("r34:begin");
        setlib_fn p_setlib = (setlib_fn)(void *)GetProcAddress(h, "tcc_set_lib_path");
        addsym_fn p_addsym = (addsym_fn)(void *)GetProcAddress(h, "tcc_add_symbol");
        run_mode_fn p_run_mode = (run_mode_fn)(void *)GetProcAddress(h, "tcc_run_mode");
        img_load_fn p_img_load = (img_load_fn)(void *)GetProcAddress(h, "tinyc_image_load_file");
        img_load_mem_fn p_img_load_mem = (img_load_mem_fn)(void *)GetProcAddress(h, "tinyc_image_load_memory");
        img_run_fn p_img_run = (img_run_fn)(void *)GetProcAddress(h, "tinyc_image_run");
        img_sym_fn p_img_sym = (img_sym_fn)(void *)GetProcAddress(h, "tinyc_image_symbol");
        img_free_fn p_img_free = (img_free_fn)(void *)GetProcAddress(h, "tinyc_image_free");
        img_err_fn p_img_err = (img_err_fn)(void *)GetProcAddress(h, "tinyc_image_last_error");
        check(p_setlib && p_addsym && p_run_mode && p_img_load && p_img_load_mem
                && p_img_run && p_img_sym && p_img_free && p_img_err,
              "r34 exports resolve: tcc_run_mode, tinyc_image_*");
        char libdir[MAX_PATH];
        {
            const char *slash;
            strncpy(libdir, exe, sizeof(libdir) - 1);
            libdir[sizeof(libdir) - 1] = 0;
            slash = strrchr(libdir, '\\');
            if (!slash) slash = strrchr(libdir, '/');
            if (slash) libdir[slash - libdir] = 0;
        }
        char *av[] = { (char *)"prog", NULL };
        TCCRunStatus st;
        void *s;
        int rc;

        /* in-process mode is tcc_run with a status report */
        s = p_new();
        p_setlib(s, libdir);
        p_outtype(s, TCC_OUTPUT_MEMORY);
        check(p_compile(s, "int main(void) { return 7; }") == 0,
              "r34 compile in-process guest");
        rc = p_run_mode(s, TCC_RUN_IN_PROCESS, 1, av, &st);
        check(rc == 0 && st.kind == 0 && st.exit_code == 7,
              "r34 run_mode in-process reports exit code 7");
        p_del(s);

        /* subprocess mode without host symbols: with EXE output
         * type the program is written to a temporary executable
         * and run as a real process; the parent reports its exit
         * code */
        s = p_new();
        p_setlib(s, libdir);
        p_outtype(s, TCC_OUTPUT_EXE);
        check(p_compile(s, "int main(void) { return 42; }") == 0,
              "r34 compile subprocess guest");
        rc = p_run_mode(s, TCC_RUN_SUBPROCESS, 1, av, &st);
        check(rc == 0 && st.kind == 0 && st.exit_code == 42,
              "r34 run_mode subprocess (file) reports exit code 42");
        p_del(s);

        /* subprocess mode without host symbols and with MEMORY
         * output type takes the same file path: the program is
         * linked as an EXE into a temporary file for the run.
         * It must never reach mirror transfer: that path exists
         * only for states whose host addresses a written file
         * cannot carry. */
        s = p_new();
        p_setlib(s, libdir);
        p_outtype(s, TCC_OUTPUT_MEMORY);
        check(p_compile(s, "int main(void) { return 42; }") == 0,
              "r34 compile MEMORY subprocess guest");
        rc = p_run_mode(s, TCC_RUN_SUBPROCESS, 1, av, &st);
        check(rc == 0 && st.kind == 0 && st.exit_code == 42,
              "r34 run_mode subprocess (MEMORY, file) reports exit code 42");
        p_del(s);

        /* a crashing guest in subprocess mode ends the child with
         * the exception code as its exit status; the host lives */
        s = p_new();
        p_setlib(s, libdir);
        p_outtype(s, TCC_OUTPUT_EXE);
        check(p_compile(s, "int main(void) { *(volatile int*)0 = 1; return 0; }") == 0,
              "r34 compile crashing guest");
        rc = p_run_mode(s, TCC_RUN_SUBPROCESS, 1, av, &st);
        check(rc == 0 && st.kind == 0
                && (unsigned)st.exit_code == 0xC0000005u,
              "r34 run_mode subprocess crash reports 0xC0000005");
        p_del(s);

        /* subprocess mode with a host symbol: outputFile is closed
         * to such states, so the run goes through mirror transfer -
         * this program is relaunched suspended, maps the relocated
         * image from shared memory at the same address, and the
         * host_triple call in the guest reaches this process's
         * function in the child */
        SetEnvironmentVariableA("TINYC_EXE_PATH", exe);
        /* the mirror child hook returns 0 when this process is not
         * a mirror child (no TINYC_MIRROR_CHILD in the
         * environment); the hook binds the library itself, so this
         * also covers the entry path a relaunched child takes
         * before the transfer */
        {
            mirror_check_fn p_check = (mirror_check_fn)(void *)
                GetProcAddress(h, "tinyc_mirror_child_check");
            char *av0[] = { (char *)"prog", NULL };
            check(p_check != NULL && p_check(1, av0) == 0,
                  "r34 mirror hook returns 0 for a non-mirror process");
        }
        s = p_new();
        p_setlib(s, libdir);
        p_outtype(s, TCC_OUTPUT_MEMORY);
        check(p_addsym(s, "host_triple", (const void *)host_triple) == 0,
              "r34 addSymbol host_triple");
        check(p_compile(s, "extern int host_triple(int);\n"
                           "int main(void) { return host_triple(14); }") == 0,
              "r34 compile mirror guest");
        {
            long mark_off = markers_size();
            rc = p_run_mode(s, TCC_RUN_SUBPROCESS, 1, av, &st);
            if (!(rc == 0 && st.kind == 0 && st.exit_code == 42))
                printf("mirror transfer: rc=%d kind=%d exit_code=%d "
                    "(want rc=0 kind=0 exit_code=42)\n",
                    rc, st.kind, st.exit_code);
            check(rc == 0 && st.kind == 0 && st.exit_code == 42,
                  "r34 run_mode subprocess (mirror transfer) reports exit code 42");
            /* the child verified its own argv before taking over
             * and marked it clean of the handshake flag: the
             * handshake rides in the environment, so the relaunched
             * host's argv is its own invocation, word for word */
            check(markers_since(mark_off, "mirror-child:argv-clean"),
                  "r34 mirror child argv carries no handshake flag");
        }
        p_del(s);

        /* the loader on a PE the CLI built earlier in this test
         * (win_hello.exe, returns 0) and on a fresh one returning
         * 42: in-process runs execute the mapped image directly */
        {
            char a0[] = "tinyc", a1[] = "win_guest.c", a2[] = "-o", a3[] = "win_guest.exe";
            char *args[] = { a0, a1, a2, a3, NULL };
            FILE *f = fopen("win_guest.c", "wb");
            fputs("int main(void) { return 42; }\n", f);
            fclose(f);
            check(p_main(4, args) == 0, "r34 tinyc_main builds win_guest.exe");
            void *img = p_img_load("win_guest.exe");
            check(img != NULL, "r34 loader loads the PE guest");
            if (!img)
                printf("  loader error: %s\n", p_img_err());
            if (img) {
                rc = p_img_run(img, TCC_RUN_IN_PROCESS, 1, av, &st);
                check(rc == 0 && st.kind == 0 && st.exit_code == 42,
                      "r34 loader in-process run reports exit code 42");
                rc = p_img_run(img, TCC_RUN_SUBPROCESS, 1, av, &st);
                check(rc == 0 && st.kind == 0 && st.exit_code == 42,
                      "r34 loader subprocess run reports exit code 42");
                p_img_free(img);
            }
            /* the same image from memory bytes */
            f = fopen("win_guest.exe", "rb");
            if (f) {
                static unsigned char bytes[1 << 20];
                size_t n = fread(bytes, 1, sizeof bytes, f);
                fclose(f);
                void *mimg = p_img_load_mem(bytes, n, "win_guest.exe");
                check(mimg != NULL, "r34 loader loads the PE guest from memory");
                if (mimg) {
                    rc = p_img_run(mimg, TCC_RUN_IN_PROCESS, 1, av, &st);
                    check(rc == 0 && st.kind == 0 && st.exit_code == 42,
                          "r34 loader memory run reports exit code 42");
                    p_img_free(mimg);
                }
            }
            /* a non-image is refused with a named error */
            check(p_img_load("win_guest.c") == NULL && p_img_err()[0],
                  "r34 loader refuses a non-image with an error");
        }

        /* Round 68: the loader registers the guest image's
         * function table (.pdata) with this process, so the system
         * unwinder can walk guest frames - the guest's own
         * longjmp, SEH and C++ exceptions depend on it. The checks
         * below pin the registration itself (the unwinder's lookup
         * finds the guest's entries while the image is loaded and
         * stops finding them once it is freed), the end-to-end
         * effect (a longjmp across 25 guest frames lands back with
         * the right value, both in a DLL called directly and in an
         * EXE run through the loader entry), and the per-load
         * lifecycle (the table is removed when the image is freed
         * and a fresh load of the same file registers it again).
         * Against the pre-fix loader the lookup check fails
         * outright and the direct-call longjmp dies in the unwind
         * (an access violation on a frame-local value misread as
         * an address, recorded in the markers file) - under Wine
         * as well as on real Windows, where the same walk raises
         * STATUS_BAD_FUNCTION_TABLE. */
        {
            char a0[] = "tinyc", a1[] = "win_guest_dll.c",
                 a2[] = "-shared", a3[] = "-o", a4[] = "win_guest_dll.dll";
            char *dargs[] = { a0, a1, a2, a3, a4, NULL };
            FILE *f = fopen("win_guest_dll.c", "wb");
            fputs("#include <setjmp.h>\n"
                  "static jmp_buf jb;\n"
                  "static long sinkv;\n"
                  "static long dive(int n) {\n"
                  "    long a = n * 111 + 7, b = a * 3 ^ n, c = b + sinkv;\n"
                  "    sinkv = c;\n"
                  "    if (n <= 0) longjmp(jb, 77);\n"
                  "    return dive(n - 1) + b;\n"
                  "}\n"
                  "__declspec(dllexport) long guest_dive(int n) {\n"
                  "    int v = setjmp(jb);\n"
                  "    if (v == 0) return dive(n);\n"
                  "    return v;\n"
                  "}\n", f);
            fclose(f);
            check(p_main(5, dargs) == 0, "r68 tinyc_main builds win_guest_dll.dll");
            void *dimg = p_img_load("win_guest_dll.dll");
            check(dimg != NULL, "r68 loader loads the DLL guest");
            if (!dimg)
                printf("  loader error: %s\n", p_img_err());
            if (dimg) {
                typedef long (*dive_fn)(int);
                dive_fn p_dive = (dive_fn)p_img_sym(dimg, "guest_dive");
                check(p_dive != NULL, "r68 loader resolves guest_dive");
                if (p_dive) {
                    DWORD64 ibase = 0;
                    PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(
                        (DWORD64)(uintptr_t)p_dive, &ibase, NULL);
                    check(rf != NULL && ibase != 0
                            && (DWORD64)(uintptr_t)p_dive - ibase
                                   >= rf->BeginAddress
                            && (DWORD64)(uintptr_t)p_dive - ibase
                                   < rf->EndAddress,
                          "r68 unwinder lookup finds the loaded guest's function table");
                    check(p_dive(24) == 77,
                          "r68 guest longjmp across 25 frames returns through the loader-called DLL");
                }
                /* freeing the image removes its table, and the
                 * same file loads again afterwards with a working
                 * table: registration is per load, removal per
                 * free. (Two copies of a TCC-built image cannot be
                 * mapped at once - TCC images carry no base
                 * relocation directory, so the second copy cannot
                 * take a non-preferred base; that is the loader's
                 * pre-existing PIE-only rule, not a registration
                 * limit. Images with relocations coexist, each
                 * registered at its own base.) */
                p_img_free(dimg);
                {
                    DWORD64 ibase2 = 0;
                    check(RtlLookupFunctionEntry(
                              (DWORD64)(uintptr_t)p_dive, &ibase2,
                              NULL) == NULL,
                          "r68 function table is removed when the image is freed");
                }
                void *dimg2 = p_img_load("win_guest_dll.dll");
                check(dimg2 != NULL, "r68 loader loads the DLL guest again after the free");
                if (!dimg2)
                    printf("  loader error: %s\n", p_img_err());
                if (dimg2) {
                    typedef long (*dive_fn)(int);
                    dive_fn p_dive2 = (dive_fn)p_img_sym(dimg2, "guest_dive");
                    DWORD64 ibase3 = 0;
                    PRUNTIME_FUNCTION rf2 = p_dive2
                        ? RtlLookupFunctionEntry(
                              (DWORD64)(uintptr_t)p_dive2, &ibase3, NULL)
                        : NULL;
                    check(rf2 != NULL,
                          "r68 reloaded image's function table is registered again");
                    if (p_dive2)
                        check(p_dive2(24) == 77,
                              "r68 reloaded image still runs its longjmp guest");
                    p_img_free(dimg2);
                }
            }
            /* the same longjmp shape as an EXE run through the
             * loader's entry path (CRT _start -> main) */
            char b0[] = "tinyc", b1[] = "win_guest_jmp.c",
                 b2[] = "-o", b3[] = "win_guest_jmp.exe";
            char *jargs[] = { b0, b1, b2, b3, NULL };
            f = fopen("win_guest_jmp.c", "wb");
            fputs("#include <setjmp.h>\n"
                  "static jmp_buf jb;\n"
                  "static volatile long acc;\n"
                  "static long dive(int n) {\n"
                  "    long a = n * 111 + 7, b = a * 3 ^ n, c = b + acc;\n"
                  "    acc = c;\n"
                  "    if (n <= 0) longjmp(jb, 1);\n"
                  "    return dive(n - 1) + b;\n"
                  "}\n"
                  "int main(void) {\n"
                  "    if (setjmp(jb) == 0) { dive(24); return 1; }\n"
                  "    return acc != 0 ? 42 : 2;\n"
                  "}\n", f);
            fclose(f);
            check(p_main(4, jargs) == 0, "r68 tinyc_main builds win_guest_jmp.exe");
            void *jimg = p_img_load("win_guest_jmp.exe");
            check(jimg != NULL, "r68 loader loads the longjmp EXE guest");
            if (jimg) {
                rc = p_img_run(jimg, TCC_RUN_IN_PROCESS, 1, av, &st);
                check(rc == 0 && st.kind == 0 && st.exit_code == 42,
                      "r68 loader in-process run of the longjmp guest reports exit code 42");
                p_img_free(jimg);
            }
        }
        mark("r34:done");
    }

    mark("done");
    printf(failures ? "WIN HOST TEST: FAIL (%d)\n" : "WIN HOST TEST: PASS\n", failures);
    return failures ? 1 : 0;
}
