/*
 * pglobals.c - the __p_ accessors for the runtime's
 * process globals, for the win32 target: __p___argc,
 * __p___argv, __p___wargv, __p__environ, __p__wenviron,
 * __p__pgmptr, __p__wpgmptr, __p__acmdln, __p__wcmdln,
 * __p__fmode and __p__commode.  stdlib.h declares the
 * first seven for 32-bit only, but the globals they
 * address are data exports of msvcrt.dll on this target
 * too - __argc, __argv and their kin, which the
 * runtime's startup fills through __getmainargs when
 * the C startup runs - and each accessor is by
 * definition the address of its global.  That address
 * is the value of the global's import pointer (the
 * _imp_ symbol the headers use for the same globals),
 * so each accessor returns it.  build.sh compiles
 * this file with the win32 cross compiler and merges
 * the object into libtcc1.a, which every program links.
 */
#include <stdlib.h>
#include <wchar.h>

extern char **_imp___acmdln;
extern wchar_t **_imp___wcmdln;
extern int *_imp___commode;

int *__cdecl __p___argc(void)
{
    return _imp____argc;
}

char ***__cdecl __p___argv(void)
{
    return _imp____argv;
}

wchar_t ***__cdecl __p___wargv(void)
{
    return _imp____wargv;
}

char ***__cdecl __p__environ(void)
{
    return _imp___environ;
}

wchar_t ***__cdecl __p__wenviron(void)
{
    return _imp___wenviron;
}

char **__cdecl __p__pgmptr(void)
{
    return _imp___pgmptr;
}

wchar_t **__cdecl __p__wpgmptr(void)
{
    return _imp___wpgmptr;
}

char **__cdecl __p__acmdln(void)
{
    return _imp___acmdln;
}

wchar_t **__cdecl __p__wcmdln(void)
{
    return _imp___wcmdln;
}

int *__cdecl __p__fmode(void)
{
    return _imp___fmode;
}

int *__cdecl __p__commode(void)
{
    return _imp___commode;
}
