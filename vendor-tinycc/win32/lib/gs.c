/*
 * gs.c - the stack buffer overrun cookie for the win32
 * target.  process.h declares __security_cookie,
 * __security_init_cookie, __security_check_cookie and
 * __report_gsfailure, and msvcrt.dll exports none of
 * them; the cookie is a per-process value the program
 * itself owns, seeded here with the conventional
 * default and replaced by __security_init_cookie with
 * a value mixed from the system time, the process and
 * thread identifiers and the performance counter,
 * confined to 48 bits.  A failed check raises the
 * stack buffer overrun exception (0xc0000409, fast
 * fail code 2) as a noncontinuable exception, which
 * ends the process with that code.  build.sh compiles
 * this file with the win32 cross compiler and merges
 * the object into libtcc1.a, which every program links.
 */
#include <stdint.h>
#include <windows.h>

#define __GS_DEFAULT 0x00002B992DDFA232ULL

uintptr_t __security_cookie = (uintptr_t) __GS_DEFAULT;

void __cdecl __security_init_cookie(void)
{
    FILETIME ft;
    LARGE_INTEGER pc;
    unsigned __int64 v;
    if (__security_cookie != (uintptr_t) __GS_DEFAULT)
        return;
    GetSystemTimeAsFileTime(&ft);
    v = ((unsigned __int64) ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    v ^= GetCurrentProcessId();
    v ^= GetCurrentThreadId();
    if (QueryPerformanceCounter(&pc))
        v ^= (unsigned __int64) pc.QuadPart;
    v ^= (unsigned __int64) (uintptr_t) &__security_cookie;
    v &= 0x0000FFFFFFFFFFFFULL;
    if (v == __GS_DEFAULT)
        v++;
    __security_cookie = (uintptr_t) v;
}

void __cdecl __report_gsfailure(uintptr_t _Cookie)
{
    ULONG_PTR args[1];
    (void) _Cookie;
    args[0] = 2; /* FAST_FAIL_STACK_COOKIE_CHECK_FAILURE */
    RaiseException(0xC0000409, EXCEPTION_NONCONTINUABLE, 1, args);
    TerminateProcess(GetCurrentProcess(), 0xC0000409);
}

void __cdecl __security_check_cookie(uintptr_t _Cookie)
{
    if (_Cookie != __security_cookie)
        __report_gsfailure(_Cookie);
}
