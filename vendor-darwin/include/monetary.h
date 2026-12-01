/* monetary.h - monetary formatting, Darwin.
 *
 * Written for this package from the POSIX strfmon
 * requirements: the base header declares strfmon alone (the
 * locale-object variant lives in the platform's xlocale
 * surface, outside this header set).
 */

#ifndef _TINYC_DARWIN_MONETARY_H
#define _TINYC_DARWIN_MONETARY_H

#include <sys/types.h>

ssize_t strfmon(char *s, size_t maxsize, const char *format, ...);

#endif /* _TINYC_DARWIN_MONETARY_H */
