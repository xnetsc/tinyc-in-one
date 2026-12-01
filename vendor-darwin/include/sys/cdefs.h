/* sys/cdefs.h - compiler and declaration conveniences, Darwin.
 *
 * Written for this package from the roles the Darwin headers
 * assign this file: the declaration brackets and the handful
 * of macro spellings portable BSD code expects to find here.
 * Only the portable core is declared; the SDK's feature-test
 * and symbol-renaming machinery is not part of it.
 */

#ifndef _TINYC_DARWIN_SYS_CDEFS_H
#define _TINYC_DARWIN_SYS_CDEFS_H

#if defined(__cplusplus)
#define __BEGIN_DECLS extern "C" {
#define __END_DECLS }
#else
#define __BEGIN_DECLS
#define __END_DECLS
#endif

#ifndef __P
#define __P(protos) protos
#endif

#ifndef __CONCAT
#define __CONCAT1(x, y) x##y
#define __CONCAT(x, y) __CONCAT1(x, y)
#endif

#ifndef __STRING
#define __STRING(x) #x
#define __XSTRING(x) __STRING(x)
#endif

#endif /* _TINYC_DARWIN_SYS_CDEFS_H */
