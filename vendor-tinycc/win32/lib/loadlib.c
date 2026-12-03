/*
 * loadlib.c - _loaddll, _unloaddll, _getdllprocaddr and
 * _get_winver for the win32 target.  The headers declare
 * them, but msvcrt.dll does not export them; they are
 * the runtime's spellings of the module-loading surface
 * that kernel32.dll does export (LoadLibraryA,
 * FreeLibrary, GetProcAddress), and of the _winver data
 * the runtime maintains, so each is implemented over
 * that surface with the semantics the headers specify.
 * build.sh compiles this file with the win32 cross
 * compiler and merges the object into libtcc1.a, which
 * every program links.
 */
#include <stdlib.h>
#include <errno.h>
#include <windows.h>

void __cdecl _invalid_parameter(const wchar_t *, const wchar_t *,
    const wchar_t *, unsigned int, uintptr_t);

intptr_t __cdecl _loaddll(char *_Filename)
{
    return (intptr_t) LoadLibraryA(_Filename);
}

int __cdecl _unloaddll(intptr_t _Handle)
{
    return FreeLibrary((HMODULE) _Handle) ? 0 : -1;
}

int (__cdecl *__cdecl _getdllprocaddr(intptr_t _Handle,
    char *_ProcedureName, intptr_t _Ordinal))(void)
{
    if (_ProcedureName != NULL)
        return (int (__cdecl *)(void)) GetProcAddress(
            (HMODULE) _Handle, _ProcedureName);
    return (int (__cdecl *)(void)) GetProcAddress(
        (HMODULE) _Handle, (LPCSTR) _Ordinal);
}

errno_t __cdecl _get_winver(unsigned int *_Value)
{
    if (_Value == NULL) {
        _invalid_parameter(L"", L"", L"", 0, 0);
        return EINVAL;
    }
    *_Value = _winver;
    return 0;
}
