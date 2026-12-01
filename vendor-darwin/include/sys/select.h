/* sys/select.h - synchronous I/O multiplexing, Darwin.
 *
 * Written for this package from the POSIX requirements: the
 * fd_set machinery lives in <sys/types.h> in this header set
 * (as the platform's own <sys/types.h> also carries it), and
 * this header adds pselect and the FD_COPY convenience macro.
 */

#ifndef _TINYC_DARWIN_SYS_SELECT_H
#define _TINYC_DARWIN_SYS_SELECT_H

#include <sys/types.h>
#include <signal.h>
#include <time.h>

#ifndef FD_COPY
#define FD_COPY(from, to) (*(to) = *(from))
#endif

int pselect(int nfds, fd_set *readfds, fd_set *writefds,
	fd_set *errorfds, const struct timespec *timeout,
	const sigset_t *sigmask);

#endif /* _TINYC_DARWIN_SYS_SELECT_H */
