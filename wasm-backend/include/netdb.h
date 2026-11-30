/* netdb.h — name-resolution layouts for the wasm32 sysroot.
 *
 * The bundled libcurl build resolves names through the host
 * shim layer (tinyc_xport_getaddrinfo / _freeaddrinfo /
 * _gethostbyname), which serves synthetic addresses from this
 * layout: the shim layer keeps the id -> host/port table and
 * performs the real resolution inside the platform fetch /
 * WebSocket it later opens. The layouts are the RFC 3493
 * shapes at wasm32 (ILP32) alignment; the shim layer reads and
 * writes them byte for byte as laid out here.
 */
#ifndef _TINYC_NETDB_H
#define _TINYC_NETDB_H

#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>

struct hostent {
	char *h_name;
	char **h_aliases;
	int h_addrtype;
	int h_length;
	char **h_addr_list;
};
#define h_addr h_addr_list[0]

struct addrinfo {
	int ai_flags;
	int ai_family;
	int ai_socktype;
	int ai_protocol;
	socklen_t ai_addrlen;
	char *ai_canonname;
	struct sockaddr *ai_addr;
	struct addrinfo *ai_next;
};

/* getaddrinfo flags */
#define AI_PASSIVE 0x0001
#define AI_CANONNAME 0x0002
#define AI_NUMERICHOST 0x0004
#define AI_V4MAPPED 0x0008
#define AI_ALL 0x0010
#define AI_ADDRCONFIG 0x0020
#define AI_NUMERICSERV 0x0400

/* getaddrinfo error codes (glibc values) */
#define EAI_BADFLAGS -1
#define EAI_NONAME -2
#define EAI_AGAIN -3
#define EAI_FAIL -4
#define EAI_FAMILY -6
#define EAI_SOCKTYPE -7
#define EAI_SERVICE -8
#define EAI_MEMORY -10
#define EAI_SYSTEM -11
#define EAI_OVERFLOW -12

#define NI_MAXHOST 1025
#define NI_MAXSERV 32

int getaddrinfo(const char *node, const char *service,
		const struct addrinfo *hints, struct addrinfo **res);
void freeaddrinfo(struct addrinfo *res);
struct hostent *gethostbyname(const char *name);
const char *gai_strerror(int errcode);

#endif /* _TINYC_NETDB_H */
