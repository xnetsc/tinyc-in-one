/* netinet/in.h — Internet address types and constants for the
 * wasm32 sysroot.
 *
 * The browser environment gives guest code no raw socket
 * facility; this header exists for the bundled libcurl build,
 * whose transport is the host shim layer (tinyc_xport_*). It
 * carries the address layouts the library and the shim layer
 * share: the shim reads sockaddr_in / sockaddr_in6 out of
 * guest memory byte for byte as laid out here. The protocol
 * and socket-option constants carry their Linux values, which
 * are the values the shim layer interprets.
 */
#ifndef _TINYC_NETINET_IN_H
#define _TINYC_NETINET_IN_H

#include <stdint.h>
#include <sys/types.h>
#include <sys/socket.h>

typedef uint32_t in_addr_t;
struct in_addr {
	in_addr_t s_addr;
};

struct sockaddr_in {
	sa_family_t sin_family;
	uint16_t sin_port;	/* network byte order */
	struct in_addr sin_addr;
	unsigned char sin_zero[8];
};

struct in6_addr {
	unsigned char s6_addr[16];
};

struct sockaddr_in6 {
	sa_family_t sin6_family;
	uint16_t sin6_port;	/* network byte order */
	uint32_t sin6_flowinfo;
	struct in6_addr sin6_addr;
	uint32_t sin6_scope_id;
};

#define INADDR_ANY ((in_addr_t)0x00000000)
#define INADDR_BROADCAST ((in_addr_t)0xffffffff)
#define INADDR_LOOPBACK ((in_addr_t)0x7f000001)
#define INADDR_NONE ((in_addr_t)0xffffffff)

#define IPPROTO_IP 0
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define IPPROTO_IPV6 41

/* Address families and socket types live here for the bundled
 * library build (the shipped sys/socket.h is types-only). */
#define AF_UNSPEC 0
#define AF_UNIX 1
#define AF_LOCAL 1
#define AF_INET 2
#define AF_INET6 10
#define PF_INET AF_INET
#define PF_INET6 AF_INET6
#define PF_UNSPEC AF_UNSPEC

#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_RAW 3

#define SOL_SOCKET 1
#define SO_REUSEADDR 2
#define SO_ERROR 4
#define SO_TYPE 3
#define SO_KEEPALIVE 9
#define SO_RCVBUF 8
#define SO_SNDBUF 7
#define SO_LINGER 13
#define SO_BROADCAST 6
#define SO_DONTROUTE 5
#define SO_RCVTIMEO 20
#define SO_SNDTIMEO 21
#define SO_ACCEPTCONN 30

#define MSG_NOSIGNAL 0x4000
#define MSG_DONTWAIT 0x40
#define MSG_PEEK 0x02

#endif /* _TINYC_NETINET_IN_H */
