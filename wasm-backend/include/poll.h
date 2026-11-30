/* poll.h — the pollfd layout for the wasm32 sysroot.
 *
 * The bundled libcurl build polls its transport sockets
 * through the host shim layer (tinyc_xport_poll), which reads
 * this layout out of guest memory. The event bits carry their
 * Linux values.
 */
#ifndef _TINYC_POLL_H
#define _TINYC_POLL_H

struct pollfd {
	int fd;
	short events;
	short revents;
};

#define POLLIN 0x001
#define POLLPRI 0x002
#define POLLOUT 0x004
#define POLLERR 0x008
#define POLLHUP 0x010
#define POLLNVAL 0x020
#define POLLRDNORM 0x040
#define POLLRDBAND 0x080
#define POLLWRNORM 0x100
#define POLLWRBAND 0x200
#define POLLRDHUP 0x2000

typedef unsigned long nfds_t;

int poll(struct pollfd *fds, nfds_t nfds, int timeout);

#endif /* _TINYC_POLL_H */
