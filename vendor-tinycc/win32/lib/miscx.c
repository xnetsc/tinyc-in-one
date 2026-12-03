/*
 * miscx.c - remaining entry points the headers declare
 * but msvcrt.dll does not export, for the win32 target.
 * lldiv and imaxdiv are the division pairs the runtime
 * only exports in their int and long forms.  isblank
 * and iswblank are the blank class of the classification
 * cores the DLL exports (_isctype, iswctype).  wctrans
 * and towctrans use the descriptor codes of the
 * runtime's own design (1 for tolower, 2 for toupper).
 * _recalloc is
 * realloc with the grown region zeroed, the old size
 * taken from _msize.  getlogin reads the user name
 * through GetUserNameA in advapi32.dll, resolved at
 * run time because that DLL is outside the default
 * import set.  The 64-bit file position spellings
 * forward
 * to the _i64 forms the DLL exports (and to _ftelli64
 * in this archive).  build.sh compiles this file with
 * the win32 cross compiler and merges the object into
 * libtcc1.a, which every program links.
 */
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include <wchar.h>
#include <wctype.h>
#include <stdio.h>
#include <unistd.h>
#include <inttypes.h>
#include <windows.h>

long long __cdecl _ftelli64(FILE *_File);

lldiv_t __cdecl lldiv(long long _Numerator, long long _Denominator)
{
    lldiv_t result;
    result.quot = _Numerator / _Denominator;
    result.rem = _Numerator % _Denominator;
    return result;
}

imaxdiv_t __cdecl imaxdiv(intmax_t _Numerator, intmax_t _Denominator)
{
    imaxdiv_t result;
    result.quot = _Numerator / _Denominator;
    result.rem = _Numerator % _Denominator;
    return result;
}

int __cdecl isblank(int _C)
{
    return _isctype(_C, _BLANK);
}

int __cdecl iswblank(wint_t _C)
{
    return iswctype(_C, 0x40) || _C == L'\t';
}

wctrans_t __cdecl wctrans(const char *_Str)
{
    if (strcmp(_Str, "toupper") == 0)
        return (wctrans_t) 2;
    if (strcmp(_Str, "tolower") == 0)
        return (wctrans_t) 1;
    return (wctrans_t) 0;
}

wint_t __cdecl towctrans(wint_t _C, wctrans_t _Desc)
{
    if (_Desc == (wctrans_t) 1)
        return towlower(_C);
    if (_Desc == (wctrans_t) 2)
        return towupper(_C);
    return _C;
}

unsigned short __cdecl _byteswap_ushort(unsigned short _Value)
{
    return (unsigned short) ((_Value >> 8) | (_Value << 8));
}

unsigned __int64 __cdecl _byteswap_uint64(unsigned __int64 _Value)
{
    return ((_Value & 0x00000000000000ffULL) << 56)
        | ((_Value & 0x000000000000ff00ULL) << 40)
        | ((_Value & 0x0000000000ff0000ULL) << 24)
        | ((_Value & 0x00000000ff000000ULL) << 8)
        | ((_Value & 0x000000ff00000000ULL) >> 8)
        | ((_Value & 0x0000ff0000000000ULL) >> 24)
        | ((_Value & 0x00ff000000000000ULL) >> 40)
        | ((_Value & 0xff00000000000000ULL) >> 56);
}

void *__cdecl _recalloc(void *_Memory, size_t _Count, size_t _Size)
{
    size_t total, old;
    void *grown;
    if (_Count != 0 && _Size > (size_t) -1 / _Count) {
        errno = ENOMEM;
        return NULL;
    }
    total = _Count * _Size;
    old = _Memory != NULL ? _msize(_Memory) : 0;
    grown = realloc(_Memory, total);
    if (grown == NULL)
        return NULL;
    if (total > old)
        memset((char *) grown + old, 0, total - old);
    return grown;
}

char *__cdecl getlogin(void)
{
    /* GetUserNameA lives in advapi32.dll, which is not
     * part of the default import set, so it is resolved
     * at run time through kernel32. */
    typedef BOOL (WINAPI *get_user_name_a)(LPSTR, LPDWORD);
    static get_user_name_a fn;
    static char name[256];
    DWORD size = (DWORD) sizeof(name);
    if (fn == NULL) {
        HMODULE dll = LoadLibraryA("advapi32.dll");
        if (dll == NULL)
            return NULL;
        fn = (get_user_name_a) GetProcAddress(dll, "GetUserNameA");
        if (fn == NULL)
            return NULL;
    }
    if (!fn(name, &size))
        return NULL;
    return name;
}

FILE *__cdecl fopen64(const char *_Filename, const char *_Mode)
{
    return fopen(_Filename, _Mode);
}

int __cdecl fseeko64(FILE *_File, long long _Offset, int _Origin)
{
    return _fseeki64(_File, _Offset, _Origin);
}

long long __cdecl ftello64(FILE *_File)
{
    return _ftelli64(_File);
}

long long __cdecl lseek64(int _FileHandle, long long _Offset,
    int _Origin)
{
    return _lseeki64(_FileHandle, _Offset, _Origin);
}
