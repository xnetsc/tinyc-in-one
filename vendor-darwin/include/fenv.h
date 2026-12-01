/* fenv.h - floating-point environment, Darwin.
 *
 * Written for this package from the C99 <fenv.h> requirements
 * and Darwin's published ABI facts.  The platform's fenv
 * implementation descends from the FreeBSD one: the exception
 * flags and rounding values below are the control-word
 * encodings the platform's fesetround writes, not the order
 * the C standard lists the names in.  Names and layouts are
 * as the SDK publishes them: on x86_64 the 0x02 flag is
 * FE_DENORMALOPERAND and fenv_t is the two 16-bit x87 words,
 * the MXCSR and 8 reserved bytes; on arm64 the 0x80 flag is
 * FE_FLUSHTOZERO and fenv_t is the FPSR and FPCR as two
 * 64-bit words.  The default-environment object is
 * _FE_DFL_ENV on both architectures; each architecture also
 * has a denormals-disabled variant object.  fenv_t is opaque
 * to programs -- fegetenv/fesetenv pass it to libSystem --
 * and only its size is ABI: 16 bytes on both architectures,
 * pinned by the probe.  fexcept_t is a 2-byte unsigned
 * integer on both architectures, likewise pinned by the
 * probe.
 */

#ifndef _TINYC_DARWIN_FENV_H
#define _TINYC_DARWIN_FENV_H

#if defined(__x86_64__)
/* x87 status-word exception bits; the rounding values are
 * the x87 control-word rounding-control field, bits 10-11,
 * which the platform's fesetround also writes, shifted, into
 * the SSE MXCSR. */
#define FE_INVALID	0x01
#define FE_DENORMALOPERAND	0x02
#define FE_DIVBYZERO	0x04
#define FE_OVERFLOW	0x08
#define FE_UNDERFLOW	0x10
#define FE_INEXACT	0x20
#define FE_ALL_EXCEPT	0x3f

#define FE_TONEAREST	0x000
#define FE_DOWNWARD	0x400
#define FE_UPWARD	0x800
#define FE_TOWARDZERO	0xc00

/* fenv_t is the x87 control and status words, the SSE
 * MXCSR and 8 reserved bytes: 16 bytes. */
typedef struct {
	unsigned short	__control;
	unsigned short	__status;
	unsigned int	__mxcsr;
	char		__reserved[8];
} fenv_t;

extern const fenv_t _FE_DFL_DISABLE_SSE_DENORMS_ENV;
#define FE_DFL_DISABLE_SSE_DENORMS_ENV (&_FE_DFL_DISABLE_SSE_DENORMS_ENV)

#elif defined(__aarch64__)
/* ARM FPSR exception-flag bits.  FE_FLUSHTOZERO is the
 * FPSR flush-to-zero flag, 0x80, and it is part of
 * FE_ALL_EXCEPT (0x9f).  The rounding values are the FPCR
 * rounding-mode field, bits 22-23 (00 nearest, 01 up, 10
 * down, 11 toward zero). */
#define FE_INVALID	0x01
#define FE_DIVBYZERO	0x02
#define FE_OVERFLOW	0x04
#define FE_UNDERFLOW	0x08
#define FE_INEXACT	0x10
#define FE_FLUSHTOZERO	0x80
#define FE_ALL_EXCEPT	0x9f

#define FE_TONEAREST	0
#define FE_UPWARD	0x400000
#define FE_DOWNWARD	0x800000
#define FE_TOWARDZERO	0xc00000

/* fenv_t is the ARM floating-point status and control
 * registers: 16 bytes. */
typedef struct {
	unsigned long long	__fpsr;
	unsigned long long	__fpcr;
} fenv_t;

extern const fenv_t _FE_DFL_DISABLE_DENORMS_ENV;
#define FE_DFL_DISABLE_DENORMS_ENV (&_FE_DFL_DISABLE_DENORMS_ENV)

#else
#error "fenv.h is only written for the two 64-bit Darwin targets"
#endif

typedef unsigned short fexcept_t;

extern const fenv_t _FE_DFL_ENV;
#define FE_DFL_ENV (&_FE_DFL_ENV)

int feclearexcept(int);
int fegetexceptflag(fexcept_t *, int);
int feraiseexcept(int);
int fesetexceptflag(const fexcept_t *, int);
int fetestexcept(int);
int fegetround(void);
int fesetround(int);
int fegetenv(fenv_t *);
int fesetenv(const fenv_t *);
int feholdexcept(fenv_t *);
int feupdateenv(const fenv_t *);

#endif
