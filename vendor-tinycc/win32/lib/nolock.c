/*
 * nolock.c - the _nolock stdio/conio entry points and
 * _ftelli64 for the win32 target.  The headers declare
 * them, but msvcrt.dll exports no entry point under
 * these names; it exports the locking forms (fclose,
 * fread, _getch, ...) and fgetpos.  The runtime's stream
 * functions take the stream's lock themselves on every
 * call and that lock is recursive, so the _nolock
 * contract - the caller already holds the stream lock -
 * is served exactly by calling the locking form: the
 * only observable difference is that the lock is taken
 * once more for the duration of the call.  _ftelli64
 * is the stream's logical position, which is what the
 * runtime's fgetpos reports.  build.sh compiles this
 * file with the win32 cross compiler and merges the
 * object into libtcc1.a, which every program links.
 */
#include <stdio.h>
#include <conio.h>
#include <direct.h>
#include <wchar.h>

int __cdecl _fclose_nolock(FILE *_File)
{
    return fclose(_File);
}

int __cdecl _fflush_nolock(FILE *_File)
{
    return fflush(_File);
}

wint_t __cdecl _fgetwc_nolock(FILE *_File)
{
    return fgetwc(_File);
}

wint_t __cdecl _fputwc_nolock(wchar_t _Ch, FILE *_File)
{
    return fputwc(_Ch, _File);
}

size_t __cdecl _fread_nolock(void *_DstBuf, size_t _ElementSize,
    size_t _Count, FILE *_File)
{
    return fread(_DstBuf, _ElementSize, _Count, _File);
}

int __cdecl _fseek_nolock(FILE *_File, long _Offset, int _Origin)
{
    return fseek(_File, _Offset, _Origin);
}

int __cdecl _fseeki64_nolock(FILE *_File, __int64 _Offset, int _Origin)
{
    return _fseeki64(_File, _Offset, _Origin);
}

long __cdecl _ftell_nolock(FILE *_File)
{
    return ftell(_File);
}

__int64 __cdecl _ftelli64(FILE *_File)
{
    fpos_t pos;
    if (fgetpos(_File, &pos) != 0)
        return -1;
    return pos;
}

__int64 __cdecl _ftelli64_nolock(FILE *_File)
{
    return _ftelli64(_File);
}

size_t __cdecl _fwrite_nolock(const void *_DstBuf, size_t _ElementSize,
    size_t _Count, FILE *_File)
{
    return fwrite(_DstBuf, _ElementSize, _Count, _File);
}

int __cdecl _ungetc_nolock(int _Ch, FILE *_File)
{
    return ungetc(_Ch, _File);
}

wint_t __cdecl _ungetwc_nolock(wint_t _Ch, FILE *_File)
{
    return ungetwc(_Ch, _File);
}

int __cdecl _getch_nolock(void)
{
    return _getch();
}

int __cdecl _getche_nolock(void)
{
    return _getche();
}

wint_t __cdecl _getwch_nolock(void)
{
    return _getwch();
}

wint_t __cdecl _getwche_nolock(void)
{
    return _getwche();
}

int __cdecl _putch_nolock(int _Ch)
{
    return _putch(_Ch);
}

wint_t __cdecl _putwch_nolock(wchar_t _Ch)
{
    return _putwch(_Ch);
}

int __cdecl _ungetch_nolock(int _Ch)
{
    return _ungetch(_Ch);
}

wint_t __cdecl _ungetwch_nolock(wint_t _Ch)
{
    return _ungetwch(_Ch);
}

char *__cdecl _getdcwd_nolock(int _Drive, char *_DstBuf, int _SizeInBytes)
{
    return _getdcwd(_Drive, _DstBuf, _SizeInBytes);
}

wchar_t *__cdecl _wgetdcwd_nolock(int _Drive, wchar_t *_DstBuf,
    int _SizeInWords)
{
    return _wgetdcwd(_Drive, _DstBuf, _SizeInWords);
}

/* The character forms are function-like macros in
 * <stdio.h> over _filbuf and _flsbuf; the archive
 * provides the functions behind the macros, with the
 * macro bodies as the definition, for callers that
 * take their address or declare them themselves. */
#undef _fgetc_nolock
#undef _fputc_nolock
#undef _getc_nolock
#undef _putc_nolock
#undef _getchar_nolock
#undef _putchar_nolock
#undef _getwc_nolock
#undef _putwc_nolock
#undef _getwchar_nolock
#undef _putwchar_nolock

int __cdecl _fgetc_nolock(FILE *_File)
{
    return --_File->_cnt >= 0 ? 0xff & *_File->_ptr++
        : _filbuf(_File);
}

int __cdecl _fputc_nolock(int _Char, FILE *_File)
{
    return --_File->_cnt >= 0
        ? 0xff & (*_File->_ptr++ = (char) _Char)
        : _flsbuf(_Char, _File);
}

int __cdecl _getc_nolock(FILE *_File)
{
    return _fgetc_nolock(_File);
}

int __cdecl _putc_nolock(int _Char, FILE *_File)
{
    return _fputc_nolock(_Char, _File);
}

int __cdecl _getchar_nolock(void)
{
    return _fgetc_nolock(stdin);
}

int __cdecl _putchar_nolock(int _Char)
{
    return _fputc_nolock(_Char, stdout);
}

wint_t __cdecl _getwc_nolock(FILE *_File)
{
    return _fgetwc_nolock(_File);
}

wint_t __cdecl _putwc_nolock(wint_t _Char, FILE *_File)
{
    return _fputwc_nolock(_Char, _File);
}

wint_t __cdecl _getwchar_nolock(void)
{
    return _fgetwc_nolock(stdin);
}

wint_t __cdecl _putwchar_nolock(wint_t _Char)
{
    return _fputwc_nolock(_Char, stdout);
}
