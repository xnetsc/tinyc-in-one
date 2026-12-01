/* alloca.h - stack allocation, Darwin.
 *
 * Written for this package from the platform's published form:
 * the header carries the alloca declaration.  (The SDK also
 * rewrites the name through a builtin macro under some
 * compilers; the declaration is the portable surface, and
 * <stdlib.h> in this set declares the same call.)
 */

#ifndef _TINYC_DARWIN_ALLOCA_H
#define _TINYC_DARWIN_ALLOCA_H

#include <sys/types.h>

void *alloca(size_t size);

#endif /* _TINYC_DARWIN_ALLOCA_H */
