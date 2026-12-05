/* limits.h - freestanding integer limits for the cpu-only
 * targets.
 *
 * The numeric model is the same on all three targets (8-bit char,
 * 16-bit short, 32-bit int, 64-bit long and long long).  The one
 * per-architecture difference is the signedness of plain char:
 * signed on x86_64, unsigned on aarch64 and riscv64 - the
 * compiler predefines __CHAR_UNSIGNED__ exactly where char is
 * unsigned, and CHAR_MIN/CHAR_MAX follow it.
 */

#ifndef _LIMITS_H
#define _LIMITS_H

#define CHAR_BIT	8
#define SCHAR_MIN	(-128)
#define SCHAR_MAX	127
#define UCHAR_MAX	255
#ifdef __CHAR_UNSIGNED__
#define CHAR_MIN	0
#define CHAR_MAX	UCHAR_MAX
#else
#define CHAR_MIN	SCHAR_MIN
#define CHAR_MAX	SCHAR_MAX
#endif
#define MB_LEN_MAX	16

#define SHRT_MIN	(-32767 - 1)
#define SHRT_MAX	32767
#define USHRT_MAX	65535

#define INT_MIN		(-2147483647 - 1)
#define INT_MAX		2147483647
#define UINT_MAX	4294967295U

#define LONG_MIN	(-9223372036854775807L - 1)
#define LONG_MAX	9223372036854775807L
#define ULONG_MAX	18446744073709551615UL

#define LLONG_MIN	(-9223372036854775807LL - 1)
#define LLONG_MAX	9223372036854775807LL
#define ULLONG_MAX	18446744073709551615ULL

#endif /* _LIMITS_H */
