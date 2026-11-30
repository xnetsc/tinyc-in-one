/* arpa/inet.h — address conversion declarations for the
 * wasm32 sysroot.
 *
 * The byte-order helpers are macros over constant expressions
 * (wasm32 is little-endian), so no link-time surface is
 * needed for them. inet_pton / inet_ntop are the bundled
 * libcurl's own implementations (its inet_pton.c / inet_ntop.c
 * compile into the library), declared here in their standard
 * form.
 */
#ifndef _TINYC_ARPA_INET_H
#define _TINYC_ARPA_INET_H

#include <stdint.h>
#include <sys/socket.h>
#include <netinet/in.h>

#define htons(x) ((uint16_t)((((x) & 0xff) << 8) | (((x) >> 8) & 0xff)))
#define ntohs(x) htons(x)
#define htonl(x) ((uint32_t)((((x) & 0xff) << 24) | (((x) & 0xff00) << 8) | \
			      (((x) >> 8) & 0xff00) | (((x) >> 24) & 0xff)))
#define ntohl(x) htonl(x)

int inet_pton(int af, const char *src, void *dst);
const char *inet_ntop(int af, const void *src, char *dst, socklen_t size);
in_addr_t inet_addr(const char *cp);

#endif /* _TINYC_ARPA_INET_H */
