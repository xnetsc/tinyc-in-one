/*
 * fenv.c - the floating point environment for the
 * win32 target.  fenv.h declares the C99 environment
 * functions and msvcrt.dll exports none of them; the
 * runtime does export the environment accessors
 * _controlfp, _statusfp, _clearfp and _fpreset, and
 * everything here is defined over them.  The FE_ flag
 * bits and the accessors' status bits name the same
 * six exceptions at different positions; the two
 * conversions below translate.  The rounding bits
 * align directly: the FE_ rounding values are the
 * _controlfp rounding values shifted by two.  Raising
 * an exception is done with the arithmetic operation
 * that produces it.  The environment image in fenv_t
 * keeps the control value in __control_word and
 * __mxcsr (low and high halves) and the status value
 * in __status_word and __tag_word, and fesetenv
 * writes back exactly what fegetenv stored.
 *
 * One corner is not exact: clearing FE_INEXACT while
 * keeping FE_OVERFLOW or FE_UNDERFLOW set (and the
 * matching corner of fesetexceptflag) re-raises the
 * kept exceptions to restore them, and raising an
 * overflow or an underflow raises FE_INEXACT with it,
 * so the cleared inexact bit comes back in that
 * combination.
 *
 * build.sh compiles this file with the win32 cross
 * compiler and merges the object into libtcc1.a, which
 * every program links.
 */
#include <fenv.h>

unsigned int __cdecl _controlfp(unsigned int _New, unsigned int _Mask);
unsigned int __cdecl _statusfp(void);
unsigned int __cdecl _clearfp(void);
void __cdecl _fpreset(void);

#define __MCW_EM 0x0008001fU
#define __MCW_RC 0x00000300U
#define __MCW_PC 0x00030000U
#define __PC_53  0x00010000U
#define __PC_64  0x00020000U
#define __RC_NEAR 0x00000000U

static int __fe_to_sw(int fe)
{
    int sw = 0;
    if (fe & FE_INVALID)
        sw |= 0x10;
    if (fe & FE_DENORMAL)
        sw |= 0x80000;
    if (fe & FE_DIVBYZERO)
        sw |= 0x08;
    if (fe & FE_OVERFLOW)
        sw |= 0x04;
    if (fe & FE_UNDERFLOW)
        sw |= 0x02;
    if (fe & FE_INEXACT)
        sw |= 0x01;
    return sw;
}

static int __sw_to_fe(unsigned int sw)
{
    int fe = 0;
    if (sw & 0x10)
        fe |= FE_INVALID;
    if (sw & 0x80000)
        fe |= FE_DENORMAL;
    if (sw & 0x08)
        fe |= FE_DIVBYZERO;
    if (sw & 0x04)
        fe |= FE_OVERFLOW;
    if (sw & 0x02)
        fe |= FE_UNDERFLOW;
    if (sw & 0x01)
        fe |= FE_INEXACT;
    return fe;
}

int __cdecl fetestexcept(int _Excepts)
{
    return __sw_to_fe(_statusfp()) & _Excepts;
}

static void __raise_one(int _Except)
{
    volatile double zero = 0.0, one = 1.0;
    volatile double big = 1.7976931348623157e308;
    volatile double tiny = 1e-300;
    switch (_Except) {
    case FE_INVALID:
        (void) (zero / zero);
        break;
    case FE_DIVBYZERO:
        (void) (one / zero);
        break;
    case FE_OVERFLOW:
        (void) (big * 2.0);
        break;
    case FE_UNDERFLOW:
        (void) (tiny * tiny);
        break;
    case FE_INEXACT:
        (void) (one / 3.0);
        break;
    default:
        /* FE_DENORMAL has no raising operation on this
         * hardware path; it follows what _statusfp
         * reports. */
        break;
    }
}

int __cdecl feraiseexcept(int _Excepts)
{
    static const int order[6] = {
        FE_INVALID, FE_DENORMAL, FE_DIVBYZERO,
        FE_OVERFLOW, FE_UNDERFLOW, FE_INEXACT
    };
    int i;
    _Excepts &= FE_ALL_EXCEPT;
    for (i = 0; i < 6; i++)
        if (_Excepts & order[i])
            __raise_one(order[i]);
    return 0;
}

int __cdecl feclearexcept(int _Excepts)
{
    int keep;
    _Excepts &= FE_ALL_EXCEPT;
    if (_Excepts == FE_ALL_EXCEPT) {
        (void) _clearfp();
        return 0;
    }
    keep = __sw_to_fe(_statusfp()) & ~_Excepts;
    (void) _clearfp();
    if (keep)
        feraiseexcept(keep);
    return 0;
}

int __cdecl fegetexceptflag(fexcept_t *_Flagp, int _Excepts)
{
    *_Flagp = (fexcept_t) fetestexcept(_Excepts);
    return 0;
}

int __cdecl fesetexceptflag(const fexcept_t *_Flagp, int _Excepts)
{
    int want = (fetestexcept(FE_ALL_EXCEPT) & ~_Excepts)
        | ((int) *_Flagp & _Excepts);
    (void) _clearfp();
    if (want)
        feraiseexcept(want & FE_ALL_EXCEPT);
    return 0;
}

int __cdecl fegetround(void)
{
    return (int) ((_controlfp(0, 0) & __MCW_RC) << 2);
}

int __cdecl fesetround(int _Round)
{
    if (_Round & ~0x0c00)
        return 1;
    (void) _controlfp((unsigned int) _Round >> 2, __MCW_RC);
    return 0;
}

int __cdecl fegetenv(fenv_t *_Env)
{
    unsigned int cw = _controlfp(0, 0);
    unsigned int sw = _statusfp();
    _Env->__control_word = (unsigned short) (cw & 0xffff);
    _Env->__unused0 = 0;
    _Env->__status_word = (unsigned short) (sw & 0xffff);
    _Env->__unused1 = 0;
    _Env->__tag_word = (unsigned short) (sw >> 16);
    _Env->__unused2 = 0;
    _Env->__ip_offset = 0;
    _Env->__ip_selector = 0;
    _Env->__opcode = 0;
    _Env->__data_offset = 0;
    _Env->__data_selector = 0;
    _Env->__unused3 = 0;
    _Env->__mxcsr = cw;
    return 0;
}

int __cdecl fesetenv(const fenv_t *_Env)
{
    if (_Env == FE_DFL_ENV) {
        _fpreset();
        (void) _clearfp();
        (void) _controlfp(__RC_NEAR, __MCW_RC);
        return 0;
    }
    if (_Env == FE_PC64_ENV) {
        (void) _controlfp(__PC_64, __MCW_PC);
        return 0;
    }
    if (_Env == FE_PC53_ENV) {
        (void) _controlfp(__PC_53, __MCW_PC);
        return 0;
    }
    {
        unsigned int cw = (unsigned int) _Env->__control_word
            | (_Env->__mxcsr & 0xffff0000U);
        unsigned int sw = (unsigned int) _Env->__status_word
            | ((unsigned int) _Env->__tag_word << 16);
        (void) _controlfp(cw & (__MCW_EM | __MCW_RC | __MCW_PC),
            __MCW_EM | __MCW_RC | __MCW_PC);
        (void) _clearfp();
        feraiseexcept(__sw_to_fe(sw));
        return 0;
    }
}

int __cdecl feholdexcept(fenv_t *_Env)
{
    fegetenv(_Env);
    (void) _clearfp();
    (void) _controlfp(__MCW_EM, __MCW_EM);
    return 0;
}

int __cdecl feupdateenv(const fenv_t *_Env)
{
    int excepts = fetestexcept(FE_ALL_EXCEPT);
    fesetenv(_Env);
    feraiseexcept(excepts);
    return 0;
}
