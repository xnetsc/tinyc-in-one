/*
 * msprintf.c - printf-family entry points the headers
 * declare but msvcrt.dll does not export, for the win32
 * target:
 *
 * - The __ms_ printf forms (__ms_printf and its kin).
 *   The name is the mingw spelling for "the runtime's
 *   own printf", and the runtime's va_list printf cores
 *   (vprintf, vfprintf, vsprintf and the wide forms)
 *   are exported, so each form forwards to the core it
 *   names.  __ms_swprintf and __ms_vswprintf name the
 *   runtime's swprintf, whose signature in this header
 *   set is the runtime's own (buffer, format, ...).
 *
 * - The positional (_p) forms whose va_list or locale
 *   cores the runtime does export: _sprintf_p over
 *   _vsprintf_p, and _swprintf_p, _scprintf_p,
 *   _scwprintf_p, _vscprintf_p, _vscwprintf_p and
 *   _vswprintf_p over the exported _l cores with a NULL
 *   locale, which is what the non-_l forms mean.
 *
 * - __mingw_snprintf and __mingw_vsnprintf, the C99
 *   snprintf contract (always NUL-terminate, return the
 *   length the full output needs) built on the exported
 *   _vsnprintf and _vscprintf: _vsnprintf alone does
 *   not terminate a truncated buffer and reports
 *   truncation as -1, so a truncated call is terminated
 *   here and recounted with _vscprintf.
 *
 * build.sh compiles this file with the win32 cross
 * compiler and merges the object into libtcc1.a, which
 * every program links.
 */
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>

/* The __ms_ printf forms. */

int __cdecl __ms_vprintf(const char *_Format, va_list _ArgList)
{
    return vprintf(_Format, _ArgList);
}

int __cdecl __ms_vfprintf(FILE *_File, const char *_Format,
    va_list _ArgList)
{
    return vfprintf(_File, _Format, _ArgList);
}

int __cdecl __ms_vsprintf(char *_Dst, const char *_Format,
    va_list _ArgList)
{
    return vsprintf(_Dst, _Format, _ArgList);
}

int __cdecl __ms_vwprintf(const wchar_t *_Format, va_list _ArgList)
{
    return vwprintf(_Format, _ArgList);
}

int __cdecl __ms_vfwprintf(FILE *_File, const wchar_t *_Format,
    va_list _ArgList)
{
    return vfwprintf(_File, _Format, _ArgList);
}

int __cdecl __ms_vswprintf(wchar_t *_Dst, const wchar_t *_Format,
    va_list _ArgList)
{
    return vswprintf(_Dst, _Format, _ArgList);
}

int __cdecl __ms_printf(const char *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = vprintf(_Format, ap);
    va_end(ap);
    return ret;
}

int __cdecl __ms_fprintf(FILE *_File, const char *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = vfprintf(_File, _Format, ap);
    va_end(ap);
    return ret;
}

int __cdecl __ms_sprintf(char *_Dst, const char *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = vsprintf(_Dst, _Format, ap);
    va_end(ap);
    return ret;
}

int __cdecl __ms_wprintf(const wchar_t *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = vwprintf(_Format, ap);
    va_end(ap);
    return ret;
}

int __cdecl __ms_fwprintf(FILE *_File, const wchar_t *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = vfwprintf(_File, _Format, ap);
    va_end(ap);
    return ret;
}

int __cdecl __ms_swprintf(wchar_t *_Dst, const wchar_t *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = vswprintf(_Dst, _Format, ap);
    va_end(ap);
    return ret;
}

/* The positional (_p) forms. */

int __cdecl _vscprintf_p(const char *_Format, va_list _ArgList)
{
    return _vscprintf_p_l(_Format, NULL, _ArgList);
}

int __cdecl _vscwprintf_p(const wchar_t *_Format, va_list _ArgList)
{
    return _vscwprintf_p_l(_Format, NULL, _ArgList);
}

int __cdecl _vswprintf_p(wchar_t *_Dst, size_t _MaxCount,
    const wchar_t *_Format, va_list _ArgList)
{
    return _vswprintf_p_l(_Dst, _MaxCount, _Format, NULL, _ArgList);
}

int __cdecl _sprintf_p(char *_Dst, size_t _MaxCount,
    const char *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = _vsprintf_p(_Dst, _MaxCount, _Format, ap);
    va_end(ap);
    return ret;
}

int __cdecl _swprintf_p(wchar_t *_Dst, size_t _MaxCount,
    const wchar_t *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = _vswprintf_p_l(_Dst, _MaxCount, _Format, NULL, ap);
    va_end(ap);
    return ret;
}

int __cdecl _scprintf_p(const char *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = _vscprintf_p_l(_Format, NULL, ap);
    va_end(ap);
    return ret;
}

int __cdecl _scwprintf_p(const wchar_t *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = _vscwprintf_p_l(_Format, NULL, ap);
    va_end(ap);
    return ret;
}

/* The C99 snprintf contract over the exported cores. */

int __cdecl __mingw_vsnprintf(char *_DstBuf, size_t _MaxCount,
    const char *_Format, va_list _ArgList)
{
    va_list ap;
    int ret;

    if (_MaxCount == 0)
        return _vscprintf(_Format, _ArgList);
    va_copy(ap, _ArgList);
    ret = _vsnprintf(_DstBuf, _MaxCount, _Format, ap);
    va_end(ap);
    if (ret < 0) {
        _DstBuf[_MaxCount - 1] = '\0';
        return _vscprintf(_Format, _ArgList);
    }
    return ret;
}

int __cdecl __mingw_snprintf(char *_DstBuf, size_t _MaxCount,
    const char *_Format, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Format);
    ret = __mingw_vsnprintf(_DstBuf, _MaxCount, _Format, ap);
    va_end(ap);
    return ret;
}
