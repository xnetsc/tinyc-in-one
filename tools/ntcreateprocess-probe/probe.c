/*
 * probe.c - Round 102 probe: NtCreateProcess / NtCreateProcessEx address
 * space clone semantics on current Windows.
 *
 * Historical background: the NT POSIX subsystem implemented fork() on top of
 * NtCreateProcess with a NULL section handle, which made the kernel clone
 * the caller's address space into the new process (copy-on-write). This
 * probe measures whether that primitive still behaves that way on a
 * current Windows build. It is a measurement harness, not product code.
 *
 * Method, per attempt (once with NtCreateProcess, once with
 * NtCreateProcessEx):
 *   1. The parent plants sentinel values that differ from the file image
 *      initial values in three kinds of storage: an initialized .data
 *      global, a heap block, and a local variable on the calling thread's
 *      stack. A real shared section mapped into the parent serves as the
 *      control channel.
 *   2. The parent captures its own thread context (RtlCaptureContext),
 *      then calls the clone primitive with SectionHandle = NULL.
 *   3. Before resuming anything, the parent reads the child's memory at
 *      the same virtual addresses (ReadProcessMemory) and compares against
 *      the sentinels. This separates "process object created" from
 *      "address space actually cloned".
 *   4. The parent writes a CHILD role flag into the child's copy of a
 *      global (WriteProcessMemory), creates a suspended thread in the
 *      child, installs the captured context on it and resumes. The child
 *      therefore continues execution at the capture point, not at the
 *      image entry point - the fork() shape.
 *   5. The child reads the three sentinels, reports them through the
 *      shared section, then overwrites its own three locations with
 *      different values and terminates.
 *   6. The parent verifies: the child's reported readings equal the
 *      sentinels (clone + resume from the clone point), the shared
 *      section counter moved (control group: the child really executed
 *      the verification path), and the parent's own three values are
 *      unchanged (copy-on-write split).
 *
 * The child path uses no CRT and no stdio: only direct memory accesses
 * and NtTerminateProcess through a pointer resolved by the parent.
 *
 * Exit code: 0 = clone semantics established by at least one API,
 *            3 = not established, 2 = harness setup failed.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

typedef long NTST;
typedef NTST (NTAPI *PFN_NtCreateProcess)(PHANDLE, ACCESS_MASK, PVOID, HANDLE,
                                           BOOLEAN, HANDLE, HANDLE, HANDLE);
typedef NTST (NTAPI *PFN_NtCreateProcessEx)(PHANDLE, ACCESS_MASK, PVOID, HANDLE,
                                             ULONG, HANDLE, HANDLE, HANDLE,
                                             BOOLEAN);
typedef NTST (NTAPI *PFN_NtCreateThreadEx)(PHANDLE, ACCESS_MASK, PVOID, HANDLE,
                                           PVOID, PVOID, ULONG, SIZE_T, SIZE_T,
                                           SIZE_T, PVOID);
typedef NTST (NTAPI *PFN_NtSetContextThread)(HANDLE, CONTEXT *);
typedef struct { HANDLE UniqueProcess; HANDLE UniqueThread; } PROBE_CLIENT_ID;
typedef struct {
    PVOID StackBase;
    PVOID StackLimit;
    PVOID StackCommit;
    PVOID StackCommitMax;
    PVOID StackReserved;
} PROBE_INITIAL_TEB;
typedef NTST (NTAPI *PFN_NtCreateThread)(PHANDLE, ACCESS_MASK, PVOID, HANDLE,
                                         PROBE_CLIENT_ID *, CONTEXT *,
                                         PROBE_INITIAL_TEB *, BOOLEAN);
typedef NTST (NTAPI *PFN_RtlCreateUserThread)(HANDLE, PVOID, BOOLEAN, ULONG,
                                              PSIZE_T, PSIZE_T, PVOID, PVOID,
                                              PHANDLE, PROBE_CLIENT_ID *);
typedef NTST (NTAPI *PFN_NtResumeThread)(HANDLE, PULONG);
typedef NTST (NTAPI *PFN_NtTerminateProcess)(HANDLE, NTST);
typedef VOID (NTAPI *PFN_RtlCaptureContext)(PCONTEXT);
typedef struct {
    ULONG dwOSVersionInfoSize;
    ULONG dwMajorVersion;
    ULONG dwMinorVersion;
    ULONG dwBuildNumber;
    ULONG dwPlatformId;
    WCHAR szCSDVersion[128];
} PROBE_OSVER;
typedef NTST (NTAPI *PFN_RtlGetVersion)(PROBE_OSVER *);
typedef NTST (NTAPI *PFN_NtQueryInformationProcess)(HANDLE, ULONG, PVOID,
                                                    ULONG, PULONG);
typedef struct {
    LONG_PTR ExitStatus;
    PVOID PebBaseAddress;
    ULONG_PTR AffinityMask;
    LONG_PTR BasePriority;
    ULONG_PTR UniqueProcessId;
    ULONG_PTR InheritedFromUniqueProcessId;
} PROBE_PBI;

#define ROLE_PARENT 0x600D0000u
#define ROLE_CHILD  0x600D0001u

#define FILE_INITIAL_DATA 0xDA000000u
#define CTL_MAGIC         0xC0DEC0DEu

typedef struct {
    volatile ULONG magic;
    volatile ULONG child_saw_data;
    volatile ULONG child_saw_heap;
    volatile ULONG child_saw_stack;
    volatile ULONG child_role_seen;
    volatile ULONG counter;   /* child increments; parent must observe it */
    volatile ULONG child_done;
} SharedCtl;

static PFN_NtCreateProcess        pNtCreateProcess;
static PFN_NtCreateProcessEx      pNtCreateProcessEx;
static PFN_NtCreateThreadEx       pNtCreateThreadEx;
static PFN_NtSetContextThread     pNtSetContextThread;
static PFN_NtCreateThread         pNtCreateThread;
static PFN_RtlCreateUserThread    pRtlCreateUserThread;
static PFN_NtResumeThread         pNtResumeThread;
static PFN_NtTerminateProcess     pNtTerminateProcess;
static PFN_RtlCaptureContext      pRtlCaptureContext;
static PFN_RtlGetVersion          pRtlGetVersion;
static PFN_NtQueryInformationProcess pNtQueryInformationProcess;

static volatile ULONG g_role = ROLE_PARENT;
/* Initialized global: lives in .data with a file image value distinct from
 * every sentinel, so a re-launched (not cloned) child would read it. */
static volatile ULONG g_data_val = FILE_INITIAL_DATA;
static volatile PVOID g_heap_ptr;
static volatile PVOID g_stack_ptr;
static volatile ULONG g_exp_data, g_exp_heap, g_exp_stack;
static SharedCtl *g_ctl;

static DECLSPEC_ALIGN(16) CONTEXT g_ctx;

static void fill_heap(ULONG seed)
{
    unsigned char *p = (unsigned char *)g_heap_ptr;
    int i;
    *(volatile ULONG *)p = seed;
    for (i = 4; i < 64; i++)
        p[i] = (unsigned char)(seed + (ULONG)i);
}

static int heap_matches(ULONG seed)
{
    const unsigned char *p = (const unsigned char *)g_heap_ptr;
    int i;
    if (*(const volatile ULONG *)p != seed)
        return 0;
    for (i = 4; i < 64; i++)
        if (p[i] != (unsigned char)(seed + (ULONG)i))
            return 0;
    return 1;
}

/* Runs only in the cloned child, resumed at the capture point. No CRT, no
 * stdio: direct memory accesses and one ntdll call through a pointer the
 * parent resolved before cloning. */
static void child_work(void)
{
    ULONG d = g_data_val;
    ULONG h = *(volatile ULONG *)g_heap_ptr;
    ULONG s = *(volatile ULONG *)g_stack_ptr;

    if (g_ctl) {
        g_ctl->child_saw_data = d;
        g_ctl->child_saw_heap = h;
        g_ctl->child_saw_stack = s;
        g_ctl->child_role_seen = g_role;
        g_ctl->counter = g_ctl->counter + 1;
    }
    /* Copy-on-write probes: overwrite our own copies. */
    g_data_val = g_exp_data ^ 0xFFFFFFFFu;
    *(volatile ULONG *)g_heap_ptr = g_exp_heap ^ 0xFFFFFFFFu;
    *(volatile ULONG *)g_stack_ptr = g_exp_stack ^ 0xFFFFFFFFu;
    if (g_ctl)
        g_ctl->child_done = 1;
    if (pNtTerminateProcess)
        pNtTerminateProcess((HANDLE)(LONG_PTR)-1, 0);
    ExitProcess(0);
}

static void NTAPI dummy_start(PVOID arg)
{
    (void)arg;
}

/* NT_TIB.StackBase / StackLimit via GS, without depending on a full
 * _TEB definition (not present in public headers). */
static PVOID tib_stack_field(int off)
{
#if defined(_MSC_VER)
    return (PVOID)(ULONG_PTR)__readgsqword((DWORD)off);
#else
    ULONG_PTR v = 0;
    if (off == 0x08)
        __asm__ volatile ("mov %%gs:0x08, %0" : "=r"(v));
    else
        __asm__ volatile ("mov %%gs:0x10, %0" : "=r"(v));
    return (PVOID)v;
#endif
}

static const char *okfail(int ok) { return ok ? "PASS" : "FAIL"; }

/* One clone attempt. Returns 1 iff every judgement point passed. */
static int run_attempt(const char *api_name, int use_ex,
                       ULONG A, ULONG B, ULONG C)
{
    HANDLE hProc = NULL, hThread = NULL;
    NTST st;
    int established = 0;
    int pread_data_ok = 0, pread_heap_ok = 0, pread_stack_ok = 0;
    ULONG got;
    SIZE_T nread;
    ULONG child_pid = 0;
    PROBE_PBI pbi;
    ULONG prev_count = 0;
    DWORD wait_rc;
    DWORD exit_code = 0xDEADBEEF;
    int child_ran, saw_ok, parent_ok, ctl_ok;

    printf("=== attempt: %s ===\n", api_name);
    if ((use_ex && !pNtCreateProcessEx) || (!use_ex && !pNtCreateProcess)) {
        printf("api: NOT EXPORTED by ntdll on this system\n");
        printf("--- %s: NOT-ESTABLISHED (api missing)\n", api_name);
        return 0;
    }

    /* Plant sentinels. */
    g_data_val = A;
    fill_heap(B);
    *(volatile ULONG *)g_stack_ptr = C;
    g_exp_data = A; g_exp_heap = B; g_exp_stack = C;
    g_ctl->child_saw_data = 0;
    g_ctl->child_saw_heap = 0;
    g_ctl->child_saw_stack = 0;
    g_ctl->child_role_seen = 0;
    g_ctl->counter = 0;
    g_ctl->child_done = 0;
    g_role = ROLE_PARENT;

    /* Capture this thread's context; the child thread resumes exactly
     * here, in this frame, on the cloned stack. */
    memset(&g_ctx, 0, sizeof(g_ctx));
    pRtlCaptureContext(&g_ctx);

    if (g_role == ROLE_CHILD)
        child_work();   /* never returns */

    /* Parent path. */
    if (use_ex)
        st = pNtCreateProcessEx(&hProc, PROCESS_ALL_ACCESS, NULL,
                                GetCurrentProcess(), 0, NULL, NULL, NULL,
                                FALSE);
    else
        st = pNtCreateProcess(&hProc, PROCESS_ALL_ACCESS, NULL,
                              GetCurrentProcess(), TRUE, NULL, NULL, NULL);
    printf("create status: 0x%08lX\n", (unsigned long)st);
    if (st != 0 || !hProc) {
        printf("--- %s: NOT-ESTABLISHED (create failed)\n", api_name);
        return 0;
    }
    child_pid = GetProcessId(hProc);
    printf("child pid: %lu\n", (unsigned long)child_pid);
    memset(&pbi, 0, sizeof(pbi));
    if (pNtQueryInformationProcess &&
        pNtQueryInformationProcess(hProc, 0, &pbi, sizeof(pbi), NULL) == 0)
        printf("child PEB base: %p\n", pbi.PebBaseAddress);
    {
        DWORD ec_at_birth = 0;
        if (GetExitCodeProcess(hProc, &ec_at_birth))
            printf("child exit code at birth: %lu (259 = STILL_ACTIVE)\n",
                   (unsigned long)ec_at_birth);
    }

    /* Judgement point 2 (first half): the child's address space must
     * already hold the sentinel values at the same addresses, before any
     * thread runs in it. */
    got = 0; nread = 0;
    if (ReadProcessMemory(hProc, (PVOID)&g_data_val, &got, sizeof(got),
                          &nread) && nread == sizeof(got) && got == A)
        pread_data_ok = 1;
    printf("pread .data @%p: got 0x%08lX want 0x%08lX [%s]\n",
           (PVOID)&g_data_val, (unsigned long)got, (unsigned long)A,
           okfail(pread_data_ok));
    got = 0; nread = 0;
    if (ReadProcessMemory(hProc, (PVOID)g_heap_ptr, &got, sizeof(got),
                          &nread) && nread == sizeof(got) && got == B)
        pread_heap_ok = 1;
    printf("pread heap  @%p: got 0x%08lX want 0x%08lX [%s]\n",
           (PVOID)g_heap_ptr, (unsigned long)got, (unsigned long)B,
           okfail(pread_heap_ok));
    got = 0; nread = 0;
    if (ReadProcessMemory(hProc, (PVOID)g_stack_ptr, &got, sizeof(got),
                          &nread) && nread == sizeof(got) && got == C)
        pread_stack_ok = 1;
    printf("pread stack @%p: got 0x%08lX want 0x%08lX [%s]\n",
           (PVOID)g_stack_ptr, (unsigned long)got, (unsigned long)C,
           okfail(pread_stack_ok));
    got = 0; nread = 0;
    if (ReadProcessMemory(hProc, (PVOID)g_ctl, &got, sizeof(got),
                          &nread) && nread == sizeof(got) && got == CTL_MAGIC)
        printf("pread shared ctl magic: MATCH\n");
    else
        printf("pread shared ctl magic: got 0x%08lX (view may not be cloned;"
               " child reports via its own view check)\n", (unsigned long)got);

    if (!pread_data_ok || !pread_heap_ok || !pread_stack_ok) {
        printf("--- %s: NOT-ESTABLISHED (process created but address space"
               " is not a clone)\n", api_name);
        TerminateProcess(hProc, 99);
        CloseHandle(hProc);
        return 0;
    }

    /* Flip the role flag in the child's copy only. Cloned pages are
     * copy-on-write: a cross-process write to a WRITECOPY page is refused
     * by NtWriteVirtualMemory, so first record the page state, then flip
     * the child page to PAGE_READWRITE (the write then privatizes it in
     * the child), write, and restore the recorded protection. */
    {
        ULONG child_role = ROLE_CHILD;
        SIZE_T nwritten = 0;
        MEMORY_BASIC_INFORMATION mbi;
        BOOL wpm;
        DWORD gle;
        memset(&mbi, 0, sizeof(mbi));
        if (VirtualQueryEx(hProc, (PVOID)&g_role, &mbi, sizeof(mbi)))
            printf("child page for role flag: state=0x%lX protect=0x%lX"
                   " type=0x%lX\n", (unsigned long)mbi.State,
                   (unsigned long)mbi.Protect, (unsigned long)mbi.Type);
        wpm = WriteProcessMemory(hProc, (PVOID)&g_role, &child_role,
                                 sizeof(child_role), &nwritten);
        gle = GetLastError();
        printf("write role flag into child (direct): %s gle=%lu\n",
               wpm ? "ok" : "FAILED", (unsigned long)gle);
        if (!wpm) {
            DWORD old_prot = 0, tmp_prot = 0;
            BOOL vp = VirtualProtectEx(hProc, (PVOID)&g_role,
                                       sizeof(child_role), PAGE_READWRITE,
                                       &old_prot);
            printf("VirtualProtectEx child page -> READWRITE: %s"
                   " old_protect=0x%lX gle=%lu\n",
                   vp ? "ok" : "FAILED", (unsigned long)old_prot,
                   (unsigned long)GetLastError());
            if (vp) {
                nwritten = 0;
                wpm = WriteProcessMemory(hProc, (PVOID)&g_role, &child_role,
                                         sizeof(child_role), &nwritten);
                printf("write role flag into child (after protect): %s"
                       " gle=%lu\n", wpm ? "ok" : "FAILED",
                       (unsigned long)GetLastError());
                VirtualProtectEx(hProc, (PVOID)&g_role, sizeof(child_role),
                                 old_prot, &tmp_prot);
            }
        }
        printf("parent role after child write: 0x%08lX (want parent value)\n",
               (unsigned long)g_role);
        if (!wpm || g_role != ROLE_PARENT) {
            printf("--- %s: NOT-ESTABLISHED (role flag write failed)\n",
                   api_name);
            TerminateProcess(hProc, 99);
            CloseHandle(hProc);
            return 0;
        }
    }

    /* Judgement point 2 (second half): resume the child at the capture
     * point. First try the modern path: NtCreateThreadEx (suspended,
     * dummy start) + NtSetContextThread with the captured context. If the
     * kernel refuses thread creation in a subsystem-style cloned process
     * there, fall back to the historically paired API: NtCreateThread,
     * which takes the full initial context and the initial TEB (here:
     * the cloned stack bounds of the capturing thread) at creation. */
    {
        int ctx_installed = 0;
        NTST st_ex = 0xFFFFFFFF, st_leg = 0xFFFFFFFF, st_ctx = 0xFFFFFFFF;
        if (pNtCreateThreadEx) {
            st_ex = pNtCreateThreadEx(&hThread, THREAD_ALL_ACCESS, NULL,
                                      hProc, (PVOID)&dummy_start, NULL,
                                      0x1 /* CREATE_SUSPENDED */, 0, 0, 0,
                                      NULL);
            printf("NtCreateThreadEx in child: 0x%08lX\n",
                   (unsigned long)st_ex);
            if (st_ex == 0 && hThread && pNtSetContextThread) {
                st_ctx = pNtSetContextThread(hThread, &g_ctx);
                printf("NtSetContextThread(captured): 0x%08lX\n",
                       (unsigned long)st_ctx);
                if (st_ctx == 0)
                    ctx_installed = 1;
            }
        }
        if (!ctx_installed && pNtCreateThread) {
            PROBE_CLIENT_ID cid;
            PROBE_INITIAL_TEB iteb;
            HANDLE hThread2 = NULL;
            memset(&cid, 0, sizeof(cid));
            memset(&iteb, 0, sizeof(iteb));
            iteb.StackBase = tib_stack_field(0x08);
            iteb.StackLimit = tib_stack_field(0x10);
            if (hThread) {
                CloseHandle(hThread);
                hThread = NULL;
            }
            st_leg = pNtCreateThread(&hThread2, THREAD_ALL_ACCESS, NULL,
                                     hProc, &cid, &g_ctx, &iteb, TRUE);
            printf("NtCreateThread (legacy, ctx+TEB supplied): 0x%08lX"
                   " child tid=%llu\n", (unsigned long)st_leg,
                   (unsigned long long)(ULONG_PTR)cid.UniqueThread);
            if (st_leg == 0 && hThread2) {
                hThread = hThread2;
                ctx_installed = 1;
            }
        }
        if (!ctx_installed && pRtlCreateUserThread && pNtSetContextThread) {
            PROBE_CLIENT_ID cid;
            HANDLE hThread3 = NULL;
            NTST st_rtl = 0xFFFFFFFF, st_ctx2 = 0xFFFFFFFF;
            memset(&cid, 0, sizeof(cid));
            if (hThread) {
                CloseHandle(hThread);
                hThread = NULL;
            }
            st_rtl = pRtlCreateUserThread(hProc, NULL, TRUE, 0, NULL, NULL,
                                          (PVOID)&dummy_start, NULL,
                                          &hThread3, &cid);
            printf("RtlCreateUserThread in child: 0x%08lX child tid=%llu\n",
                   (unsigned long)st_rtl,
                   (unsigned long long)(ULONG_PTR)cid.UniqueThread);
            if (st_rtl == 0 && hThread3) {
                st_ctx2 = pNtSetContextThread(hThread3, &g_ctx);
                printf("NtSetContextThread after RtlCreateUserThread:"
                       " 0x%08lX\n", (unsigned long)st_ctx2);
                if (st_ctx2 == 0) {
                    hThread = hThread3;
                    ctx_installed = 1;
                } else {
                    CloseHandle(hThread3);
                }
            }
            if (!ctx_installed)
                st_ctx = st_ctx2;
        }
        if (!ctx_installed) {
            printf("--- %s: NOT-ESTABLISHED (thread creation failed:"
                   " Ex=0x%08lX legacy=0x%08lX setctx=0x%08lX)\n",
                   api_name, (unsigned long)st_ex, (unsigned long)st_leg,
                   (unsigned long)st_ctx);
            TerminateProcess(hProc, 99);
            if (hThread)
                CloseHandle(hThread);
            CloseHandle(hProc);
            return 0;
        }
    }
    if (!pNtResumeThread) {
        printf("--- %s: NOT-ESTABLISHED (NtResumeThread missing)\n",
               api_name);
        TerminateProcess(hProc, 99);
        CloseHandle(hThread);
        CloseHandle(hProc);
        return 0;
    }
    st = pNtResumeThread(hThread, &prev_count);
    printf("NtResumeThread: 0x%08lX (prev suspend count %lu)\n",
           (unsigned long)st, (unsigned long)prev_count);
    if (st != 0) {
        printf("--- %s: NOT-ESTABLISHED (resume failed)\n", api_name);
        TerminateProcess(hProc, 99);
        CloseHandle(hThread);
        CloseHandle(hProc);
        return 0;
    }

    wait_rc = WaitForSingleObject(hProc, 20000);
    if (wait_rc != WAIT_OBJECT_0) {
        printf("wait for child: 0x%08lX (timeout/failure)\n",
               (unsigned long)wait_rc);
        TerminateProcess(hProc, 99);
        printf("--- %s: NOT-ESTABLISHED (child did not finish)\n", api_name);
        CloseHandle(hThread);
        CloseHandle(hProc);
        return 0;
    }
    GetExitCodeProcess(hProc, &exit_code);
    printf("child exit code: 0x%08lX\n", (unsigned long)exit_code);

    /* Judgement points 2/3 evaluated from the shared control block and
     * the parent's own memory. */
    child_ran = (g_ctl->child_done == 1);
    saw_ok = child_ran &&
             g_ctl->child_saw_data == A &&
             g_ctl->child_saw_heap == B &&
             g_ctl->child_saw_stack == C &&
             g_ctl->child_role_seen == ROLE_CHILD;
    printf("child reported: done=%lu data=0x%08lX heap=0x%08lX stack=0x%08lX"
           " role=0x%08lX [%s]\n",
           (unsigned long)g_ctl->child_done,
           (unsigned long)g_ctl->child_saw_data,
           (unsigned long)g_ctl->child_saw_heap,
           (unsigned long)g_ctl->child_saw_stack,
           (unsigned long)g_ctl->child_role_seen, okfail(saw_ok));
    ctl_ok = (g_ctl->counter == 1);
    printf("shared section counter after child: %lu (want 1) [%s]\n",
           (unsigned long)g_ctl->counter, okfail(ctl_ok));
    parent_ok = (g_data_val == A) && heap_matches(B) &&
                (*(volatile ULONG *)g_stack_ptr == C);
    printf("parent values after child exit: data=0x%08lX heap_ok=%d"
           " stack=0x%08lX [%s]\n",
           (unsigned long)g_data_val, heap_matches(B),
           (unsigned long)*(volatile ULONG *)g_stack_ptr,
           okfail(parent_ok));

    established = saw_ok && ctl_ok && parent_ok && exit_code == 0;
    printf("--- %s: %s\n", api_name,
           established ? "ESTABLISHED (clone + resume-at-clone-point + COW"
                         " split + shared control)"
                       : "NOT-ESTABLISHED (see lines above)");
    CloseHandle(hThread);
    CloseHandle(hProc);
    return established;
}

int main(void)
{
    HMODULE ntdll;
    PROBE_OSVER osv;
    HANDLE hMap;
    int est1, est2;
    volatile ULONG stack_slot = 0xC57AC000u;

    printf("NtCreateProcess(Ex) address-space clone probe (round 102)\n");
    ntdll = GetModuleHandleW(L"ntdll.dll");
    pNtCreateProcess = (PFN_NtCreateProcess)
        GetProcAddress(ntdll, "NtCreateProcess");
    pNtCreateProcessEx = (PFN_NtCreateProcessEx)
        GetProcAddress(ntdll, "NtCreateProcessEx");
    pNtCreateThreadEx = (PFN_NtCreateThreadEx)
        GetProcAddress(ntdll, "NtCreateThreadEx");
    pNtSetContextThread = (PFN_NtSetContextThread)
        GetProcAddress(ntdll, "NtSetContextThread");
    pNtCreateThread = (PFN_NtCreateThread)
        GetProcAddress(ntdll, "NtCreateThread");
    pRtlCreateUserThread = (PFN_RtlCreateUserThread)
        GetProcAddress(ntdll, "RtlCreateUserThread");
    pNtResumeThread = (PFN_NtResumeThread)
        GetProcAddress(ntdll, "NtResumeThread");
    pNtTerminateProcess = (PFN_NtTerminateProcess)
        GetProcAddress(ntdll, "NtTerminateProcess");
    pRtlCaptureContext = (PFN_RtlCaptureContext)
        GetProcAddress(ntdll, "RtlCaptureContext");
    pRtlGetVersion = (PFN_RtlGetVersion)
        GetProcAddress(ntdll, "RtlGetVersion");
    pNtQueryInformationProcess = (PFN_NtQueryInformationProcess)
        GetProcAddress(ntdll, "NtQueryInformationProcess");
    printf("exports: NtCreateProcess=%s NtCreateProcessEx=%s"
           " NtCreateThreadEx=%s NtCreateThread=%s RtlCreateUserThread=%s"
           " NtSetContextThread=%s"
           " NtResumeThread=%s RtlCaptureContext=%s\n",
           pNtCreateProcess ? "present" : "MISSING",
           pNtCreateProcessEx ? "present" : "MISSING",
           pNtCreateThreadEx ? "present" : "MISSING",
           pNtCreateThread ? "present" : "MISSING",
           pRtlCreateUserThread ? "present" : "MISSING",
           pNtSetContextThread ? "present" : "MISSING",
           pNtResumeThread ? "present" : "MISSING",
           pRtlCaptureContext ? "present" : "MISSING");
    if (!pRtlCaptureContext || !pNtTerminateProcess) {
        printf("harness: core primitives missing, cannot run\n");
        return 2;
    }
    memset(&osv, 0, sizeof(osv));
    osv.dwOSVersionInfoSize = sizeof(osv);
    if (pRtlGetVersion && pRtlGetVersion(&osv) == 0)
        printf("RtlGetVersion: %lu.%lu build %lu\n",
               (unsigned long)osv.dwMajorVersion,
               (unsigned long)osv.dwMinorVersion,
               (unsigned long)osv.dwBuildNumber);
    printf("file-initial .data value: 0x%08lX (g_data_val starts here; a"
           " merely re-launched child would read this)\n",
           (unsigned long)g_data_val);

    hMap = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                              0, 4096, NULL);
    if (!hMap) {
        printf("harness: CreateFileMapping failed (%lu)\n",
               (unsigned long)GetLastError());
        return 2;
    }
    g_ctl = (SharedCtl *)MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0,
                                       sizeof(SharedCtl));
    if (!g_ctl) {
        printf("harness: MapViewOfFile failed (%lu)\n",
               (unsigned long)GetLastError());
        return 2;
    }
    memset(g_ctl, 0, sizeof(*g_ctl));
    g_ctl->magic = CTL_MAGIC;

    g_heap_ptr = HeapAlloc(GetProcessHeap(), 0, 64);
    if (!g_heap_ptr) {
        printf("harness: HeapAlloc failed\n");
        return 2;
    }
    g_stack_ptr = (PVOID)&stack_slot;

    est1 = run_attempt("NtCreateProcess", 0,
                       0xA1111111u, 0xB1111111u, 0xC1111111u);
    est2 = run_attempt("NtCreateProcessEx", 1,
                       0xA2222222u, 0xB2222222u, 0xC2222222u);

    printf("OVERALL: %s\n",
           (est1 || est2) ? "ESTABLISHED" : "NOT-ESTABLISHED");
    fflush(stdout);
    return (est1 || est2) ? 0 : 3;
}
