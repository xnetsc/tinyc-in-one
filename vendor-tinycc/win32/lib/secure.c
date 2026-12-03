/*
 * secure.c - the checked (_s) entry points the headers
 * declare but msvcrt.dll does not export: fread_s,
 * _fread_nolock_s, _dupenv_s, _wdupenv_s and _getws_s.
 * Each is implemented over the exported base function
 * with the parameter-validation contract the _s forms
 * specify; a validation failure goes through the
 * runtime's own _invalid_parameter, which the DLL does
 * export, so the program's installed handler (or the
 * default one) is what runs.  build.sh compiles this
 * file with the win32 cross compiler and merges the
 * object into libtcc1.a, which every program links.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <errno.h>

void __cdecl _invalid_parameter(const wchar_t *, const wchar_t *,
    const wchar_t *, unsigned int, uintptr_t);

static void invalid_parameter(void)
{
    _invalid_parameter(L"", L"", L"", 0, 0);
}

size_t __cdecl fread_s(void *_DstBuf, size_t _DstSize,
    size_t _ElementSize, size_t _Count, FILE *_File)
{
    if (_DstBuf == NULL || _File == NULL) {
        invalid_parameter();
        errno = EINVAL;
        return 0;
    }
    if (_ElementSize != 0 && _Count > _DstSize / _ElementSize) {
        invalid_parameter();
        errno = EINVAL;
        return 0;
    }
    if (_ElementSize == 0 || _Count == 0)
        return 0;
    return fread(_DstBuf, _ElementSize, _Count, _File);
}

size_t __cdecl _fread_nolock_s(void *_DstBuf, size_t _DstSize,
    size_t _ElementSize, size_t _Count, FILE *_File)
{
    return fread_s(_DstBuf, _DstSize, _ElementSize, _Count, _File);
}

errno_t __cdecl _dupenv_s(char **_Buffer, size_t *_NumberOfElements,
    const char *_VarName)
{
    const char *val;
    size_t len;

    if (_Buffer == NULL || _VarName == NULL) {
        invalid_parameter();
        errno = EINVAL;
        return EINVAL;
    }
    *_Buffer = NULL;
    if (_NumberOfElements != NULL)
        *_NumberOfElements = 0;
    val = getenv(_VarName);
    if (val == NULL)
        return 0;
    len = strlen(val) + 1;
    *_Buffer = (char *) malloc(len);
    if (*_Buffer == NULL)
        return ENOMEM;
    memcpy(*_Buffer, val, len);
    if (_NumberOfElements != NULL)
        *_NumberOfElements = len;
    return 0;
}

errno_t __cdecl _wdupenv_s(wchar_t **_Buffer, size_t *_NumberOfElements,
    const wchar_t *_VarName)
{
    const wchar_t *val;
    size_t len;

    if (_Buffer == NULL || _VarName == NULL) {
        invalid_parameter();
        errno = EINVAL;
        return EINVAL;
    }
    *_Buffer = NULL;
    if (_NumberOfElements != NULL)
        *_NumberOfElements = 0;
    val = _wgetenv(_VarName);
    if (val == NULL)
        return 0;
    len = wcslen(val) + 1;
    *_Buffer = (wchar_t *) malloc(len * sizeof(wchar_t));
    if (*_Buffer == NULL)
        return ENOMEM;
    memcpy(*_Buffer, val, len * sizeof(wchar_t));
    if (_NumberOfElements != NULL)
        *_NumberOfElements = len;
    return 0;
}

wchar_t *__cdecl _getws_s(wchar_t *_Str, size_t _SizeInWords)
{
    size_t len;

    if (_Str == NULL || _SizeInWords == 0) {
        invalid_parameter();
        return NULL;
    }
    if (fgetws(_Str, (int) _SizeInWords, stdin) == NULL) {
        _Str[0] = L'\0';
        return NULL;
    }
    len = wcslen(_Str);
    if (len > 0 && _Str[len - 1] == L'\n') {
        _Str[len - 1] = L'\0';
        return _Str;
    }
    if (len == _SizeInWords - 1) {
        /* The line filled the buffer without a newline:
         * it is longer than the buffer admits.  Consume
         * the rest of the line and fail the call. */
        int ch;
        do {
            ch = fgetwc(stdin);
        } while (ch != WEOF && ch != L'\n');
        _Str[0] = L'\0';
        invalid_parameter();
        return NULL;
    }
    return _Str;
}
