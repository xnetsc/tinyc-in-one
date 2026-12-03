/*
 * strtox.c - string conversion entry points the
 * headers declare but msvcrt.dll does not export under
 * these names, for the win32 target.  The runtime
 * exports the 64-bit integer conversions (_strtoi64,
 * _strtoui64 and the wide forms) and the double
 * conversions (strtod, wcstod); the C99 intmax and
 * long long spellings are the same conversions, the
 * long double spelling is the double conversion (long
 * double is the same type as double in this target),
 * and the float spellings narrow the double result
 * with the range reporting the contract specifies.
 * build.sh compiles this file with the win32 cross
 * compiler and merges the object into libtcc1.a, which
 * every program links.
 */
#include <stdlib.h>
#include <errno.h>
#include <math.h>
#include <wchar.h>

long long __cdecl strtoimax(const char *_Str, char **_EndPtr,
    int _Radix)
{
    return _strtoi64(_Str, _EndPtr, _Radix);
}

unsigned long long __cdecl strtoumax(const char *_Str,
    char **_EndPtr, int _Radix)
{
    return _strtoui64(_Str, _EndPtr, _Radix);
}

long long __cdecl wcstoimax(const wchar_t *_Str,
    wchar_t **_EndPtr, int _Radix)
{
    return _wcstoi64(_Str, _EndPtr, _Radix);
}

unsigned long long __cdecl wcstoumax(const wchar_t *_Str,
    wchar_t **_EndPtr, int _Radix)
{
    return _wcstoui64(_Str, _EndPtr, _Radix);
}

long long __cdecl wcstoll(const wchar_t *_Str, wchar_t **_EndPtr,
    int _Radix)
{
    return _wcstoi64(_Str, _EndPtr, _Radix);
}

unsigned long long __cdecl wcstoull(const wchar_t *_Str,
    wchar_t **_EndPtr, int _Radix)
{
    return _wcstoui64(_Str, _EndPtr, _Radix);
}

long double __cdecl wcstold(const wchar_t *_Str,
    wchar_t **_EndPtr)
{
    return wcstod(_Str, _EndPtr);
}

float __cdecl wcstof(const wchar_t *_Str, wchar_t **_EndPtr)
{
    double d = wcstod(_Str, _EndPtr);
    float f = (float) d;
    if (d != 0.0 && f == 0.0f)
        errno = ERANGE;
    else if ((f == HUGE_VALF || f == -HUGE_VALF)
        && (d - d) == 0.0)
        errno = ERANGE;
    return f;
}

int __cdecl _atoflt(_CRT_FLOAT *_Result, char *_Str)
{
    double d;
    float f;
    errno = 0;
    d = strtod(_Str, NULL);
    f = (float) d;
    _Result->f = f;
    if (errno == ERANGE && (d == HUGE_VAL || d == -HUGE_VAL))
        return _OVERFLOW;
    if (d != 0.0 && (f == HUGE_VALF || f == -HUGE_VALF))
        return _OVERFLOW;
    if (d != 0.0 && f == 0.0f)
        return _UNDERFLOW;
    return 0;
}
