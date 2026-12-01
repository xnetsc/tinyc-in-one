/* sys/poll.h - I/O multiplexing, Darwin.
 *
 * Written for this package from the POSIX poll requirements
 * and Darwin's published values.  On Darwin this is the main
 * header; <poll.h> forwards to it.  The event assignments are
 * the BSD ones: POLLWRNORM is POLLOUT, the band and extension
 * bits (POLLEXTEND, POLLATTRIB, POLLNLINK, POLLWRITE) exist,
 * and nfds_t is unsigned int.  struct pollfd is 8 bytes.
 */

#ifndef _TINYC_DARWIN_SYS_POLL_H
#define _TINYC_DARWIN_SYS_POLL_H

typedef unsigned int nfds_t;

struct pollfd {
	int fd;
	short events;
	short revents;
};

#define POLLIN 0x0001
#define POLLPRI 0x0002
#define POLLOUT 0x0004
#define POLLERR 0x0008
#define POLLHUP 0x0010
#define POLLNVAL 0x0020
#define POLLRDNORM 0x0040
#define POLLRDBAND 0x0080
#define POLLWRBAND 0x0100
#define POLLWRNORM POLLOUT
#define POLLEXTEND 0x0200
#define POLLATTRIB 0x0400
#define POLLNLINK 0x0800
#define POLLWRITE 0x1000
#define POLLSTANDARD (POLLIN | POLLPRI | POLLOUT | POLLERR | POLLHUP | \
	POLLNVAL | POLLRDNORM | POLLRDBAND | POLLWRBAND | POLLEXTEND | \
	POLLATTRIB | POLLNLINK | POLLWRITE)

int poll(struct pollfd *fds, nfds_t nfds, int timeout);

#endif /* _TINYC_DARWIN_SYS_POLL_H */
