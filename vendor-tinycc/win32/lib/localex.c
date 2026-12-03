/*
 * localex.c - locale entry points the headers declare
 * but msvcrt.dll does not export under these names, for
 * the win32 target.  The runtime exports the
 * single-underscore locale factories (_create_locale,
 * _free_locale, _get_current_locale) and the _l cores
 * (_isctype_l, _iswctype_l, _vswprintf_l); the
 * double-underscore factory names are the same
 * functions under their other spelling, and the
 * remaining names are defined over those cores:
 * _ispunct_l is the _PUNCT class of _isctype_l, and the
 * iswcsym forms add the underscore character to the
 * alphanumeric and alphabetic classes.  build.sh
 * compiles this file with the win32 cross compiler and
 * merges the object into libtcc1.a, which every program
 * links.
 */
#include <ctype.h>
#include <locale.h>
#include <stdarg.h>
#include <wchar.h>

/* Several of these names are also function-like macros
 * in the headers (over the same cores used below); the
 * archive provides the functions behind the macros, for
 * callers that take their address or declare them
 * themselves.  _vswprintf_l is the exported core the
 * __vswprintf_l form forwards to; wchar.h maps the
 * name the other way, so it is declared here directly. */
#undef _ispunct_l
#undef __iswcsym
#undef __iswcsymf
#undef _iswcsym_l
#undef _iswcsymf_l
#undef _vswprintf_l
int __cdecl _vswprintf_l(wchar_t *_Dst, const wchar_t *_Format,
    _locale_t _Locale, va_list _ArgList);

_locale_t __cdecl __create_locale(int _Category, const char *_Locale)
{
    return _create_locale(_Category, _Locale);
}

void __cdecl __free_locale(_locale_t _Locale)
{
    _free_locale(_Locale);
}

_locale_t __cdecl __get_current_locale(void)
{
    return _get_current_locale();
}

int __cdecl _ispunct_l(int _C, _locale_t _Locale)
{
    return _isctype_l(_C, _PUNCT, _Locale);
}

int __cdecl __iswcsym(wint_t _C)
{
    return iswalnum(_C) || _C == L'_';
}

int __cdecl __iswcsymf(wint_t _C)
{
    return iswalpha(_C) || _C == L'_';
}

int __cdecl _iswcsym_l(wint_t _C, _locale_t _Locale)
{
    return _iswctype_l(_C, _ALPHA | _DIGIT, _Locale) || _C == L'_';
}

int __cdecl _iswcsymf_l(wint_t _C, _locale_t _Locale)
{
    return _iswctype_l(_C, _ALPHA, _Locale) || _C == L'_';
}

int __cdecl __vswprintf_l(wchar_t *_Dst, const wchar_t *_Format,
    _locale_t _Locale, va_list _ArgList)
{
    return _vswprintf_l(_Dst, _Format, _Locale, _ArgList);
}

int __cdecl __swprintf_l(wchar_t *_Dst, const wchar_t *_Format,
    _locale_t _Locale, ...)
{
    va_list ap;
    int ret;
    va_start(ap, _Locale);
    ret = _vswprintf_l(_Dst, _Format, _Locale, ap);
    va_end(ap);
    return ret;
}
