/* net_sockets_wasm.c — the net_sockets module of the wasm32
 * Mbed TLS build.
 *
 * The upstream net_sockets.c drives BSD sockets. The guest has
 * no socket facility (the wasm32 socket headers are types-only);
 * the host transport shim (tinyc_xport_*) is the only channel,
 * and its stream-shaped face is a WebSocket connection: the
 * shim terminates a guest-sent HTTP Upgrade itself and then
 * carries guest WebSocket frames over a platform WebSocket.
 * This module implements the same mbedtls_net_* API and error
 * conventions on that channel:
 *
 * - mbedtls_net_connect resolves through the shim's resolver
 *   (names are handed out synthetic addresses; the platform
 *   resolves for real inside the WebSocket open), sends the
 *   Upgrade request, and from then on speaks binary WebSocket
 *   frames, presenting their concatenated payloads to the TLS
 *   layer as the byte stream TLS expects. The far end of the
 *   connection is a WebSocket endpoint (a WebSocket-to-TCP
 *   bridge in front of a plain TCP service is the usual shape).
 * - Blocking reads poll the shim, whose poll suspends the guest
 *   until data arrives; non-blocking reads report
 *   MBEDTLS_ERR_SSL_WANT_READ when no frame payload is pending,
 *   as upstream does for a would-block socket.
 * - mbedtls_net_bind and mbedtls_net_accept fail with the
 *   upstream error codes: the platform offers no listening
 *   socket of any kind (fetch and WebSocket are client-only),
 *   so no inbound connection can ever be accepted. A TLS
 *   server is still fully usable over any connected BIO the
 *   application supplies itself (for example a shim socket
 *   pair); only the net module's accept path has no channel.
 * - UDP has no channel either: the platform has no datagram
 *   socket, so a UDP connect fails at socket creation. The
 *   DTLS protocol code is unaffected and works over a datagram
 *   BIO supplied by the application.
 */
#include "common.h"

#if defined(MBEDTLS_NET_C)

#include "mbedtls/net_sockets.h"
#include "mbedtls/error.h"

#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <poll.h>

/* The host transport shim's entry points. The wasm32 socket
 * headers declare none of them (they are types-only); the
 * declarations follow the shim's C face, the same one the wasm
 * curl build declares for its transport. */
int tinyc_xport_socket(int family, int type, int protocol);
int tinyc_xport_connect(int fd, const struct sockaddr *addr,
                        socklen_t len);
long tinyc_xport_send(int fd, const void *buf, size_t len, int flags);
long tinyc_xport_recv(int fd, void *buf, size_t len, int flags);
int tinyc_xport_close(int fd);
int tinyc_xport_poll(struct pollfd *fds, unsigned long nfds,
                     int timeout);
int tinyc_xport_getaddrinfo(const char *node, const char *service,
                            const struct addrinfo *hints,
                            struct addrinfo **res);
void tinyc_xport_freeaddrinfo(struct addrinfo *res);
int tinyc_xport_hint(int fd, const char *scheme, int flags);

/* WASI imports used for the WebSocket masking key and for
 * mbedtls_net_usleep: random_get is the host CSPRNG byte source
 * (crypto.getRandomValues) and clock_time_get id 1 is the host
 * monotonic clock; sched_yield (declared by <pthread.h>) is the
 * WASI yield, cooperating with the thread scheduler while a
 * sleep runs down. */
extern unsigned short random_get(unsigned char *buf, unsigned int len);
extern unsigned short clock_time_get(unsigned int id,
                                     unsigned long long precision,
                                     unsigned long long *result);

#ifndef EAGAIN
#define EAGAIN 11
#endif

#define TINYC_NET_MAX_CONN 32
#define TINYC_NET_RECV_CHUNK 16384

typedef struct {
    int used;               /* slot holds a live connection */
    int fd;                 /* shim fd */
    int nonblock;           /* set by mbedtls_net_set_nonblock */
    int peer_closed;        /* close frame or transport EOF seen */
    unsigned char *raw;     /* frame bytes not yet deframed */
    size_t raw_len, raw_cap;
    unsigned char *rx;      /* deframed stream bytes pending */
    size_t rx_len, rx_cap;
} tinyc_net_conn;

static tinyc_net_conn tinyc_net_conns[TINYC_NET_MAX_CONN];
static pthread_mutex_t tinyc_net_lock = PTHREAD_MUTEX_INITIALIZER;

static tinyc_net_conn *conn_claim(int fd)
{
    int i;
    tinyc_net_conn *c = NULL;

    pthread_mutex_lock(&tinyc_net_lock);
    for (i = 0; i < TINYC_NET_MAX_CONN; i++) {
        if (tinyc_net_conns[i].used && tinyc_net_conns[i].fd == fd) {
            c = &tinyc_net_conns[i];
            break;
        }
        if (c == NULL && !tinyc_net_conns[i].used) {
            c = &tinyc_net_conns[i];
        }
    }
    if (c != NULL && !(c->used && c->fd == fd)) {
        memset(c, 0, sizeof(*c));
        c->used = 1;
        c->fd = fd;
    }
    pthread_mutex_unlock(&tinyc_net_lock);
    return c;
}

static tinyc_net_conn *conn_find(int fd)
{
    int i;
    tinyc_net_conn *c = NULL;

    pthread_mutex_lock(&tinyc_net_lock);
    for (i = 0; i < TINYC_NET_MAX_CONN; i++) {
        if (tinyc_net_conns[i].used && tinyc_net_conns[i].fd == fd) {
            c = &tinyc_net_conns[i];
            break;
        }
    }
    pthread_mutex_unlock(&tinyc_net_lock);
    return c;
}

static void conn_release(tinyc_net_conn *c)
{
    pthread_mutex_lock(&tinyc_net_lock);
    free(c->raw);
    free(c->rx);
    memset(c, 0, sizeof(*c));
    pthread_mutex_unlock(&tinyc_net_lock);
}

static int buf_append(unsigned char **buf, size_t *len, size_t *cap,
                      const unsigned char *data, size_t n)
{
    if (*len + n > *cap) {
        size_t want = *cap != 0 ? *cap : 4096;
        unsigned char *nb;
        while (want < *len + n) {
            want *= 2;
        }
        nb = realloc(*buf, want);
        if (nb == NULL) {
            return -1;
        }
        *buf = nb;
        *cap = want;
    }
    memcpy(*buf + *len, data, n);
    *len += n;
    return 0;
}

/* Send one WebSocket frame (client frames are masked, per
 * RFC 6455) carrying the whole payload. Returns 0 or -1. */
static int conn_send_frame(tinyc_net_conn *c, unsigned char opcode,
                           const unsigned char *data, size_t len)
{
    unsigned char hdr[14];
    unsigned char mask[4];
    size_t hlen = 0, i;
    unsigned char *frame;
    long sent;
    size_t total, off = 0;

    hdr[hlen++] = 0x80 | opcode;
    if (len < 126) {
        hdr[hlen++] = 0x80 | (unsigned char) len;
    } else if (len <= 0xffff) {
        hdr[hlen++] = 0x80 | 126;
        hdr[hlen++] = (unsigned char) (len >> 8);
        hdr[hlen++] = (unsigned char) len;
    } else {
        int s;
        hdr[hlen++] = 0x80 | 127;
        for (s = 7; s >= 0; s--) {
            hdr[hlen++] = (unsigned char) ((unsigned long long) len >> (8 * s));
        }
    }
    if (random_get(mask, 4) != 0) {
        mask[0] = 0x5a; mask[1] = 0xa5; mask[2] = 0x3c; mask[3] = 0xc3;
    }
    memcpy(hdr + hlen, mask, 4);
    hlen += 4;

    total = hlen + len;
    frame = malloc(total);
    if (frame == NULL) {
        return -1;
    }
    memcpy(frame, hdr, hlen);
    for (i = 0; i < len; i++) {
        frame[hlen + i] = data[i] ^ mask[i & 3];
    }
    while (off < total) {
        sent = tinyc_xport_send(c->fd, frame + off, total - off, 0);
        if (sent <= 0) {
            free(frame);
            return -1;
        }
        off += (size_t) sent;
    }
    free(frame);
    return 0;
}

/* Move every complete frame in the raw buffer into the stream
 * buffer. Returns 0, or -1 on a framing/allocation error. */
static int conn_deframe(tinyc_net_conn *c)
{
    size_t at = 0;

    while (c->raw_len - at >= 2) {
        unsigned char b0 = c->raw[at];
        unsigned char b1 = c->raw[at + 1];
        int fin = (b0 & 0x80) != 0;
        unsigned char opcode = b0 & 0x0f;
        int masked = (b1 & 0x80) != 0;
        unsigned long long plen = b1 & 0x7f;
        size_t hdr = 2, i;
        unsigned char mask[4] = { 0, 0, 0, 0 };

        if (plen == 126) {
            if (c->raw_len - at < hdr + 2) {
                break;
            }
            plen = ((unsigned long long) c->raw[at + hdr] << 8) |
                   c->raw[at + hdr + 1];
            hdr += 2;
        } else if (plen == 127) {
            int s;
            if (c->raw_len - at < hdr + 8) {
                break;
            }
            plen = 0;
            for (s = 0; s < 8; s++) {
                plen = (plen << 8) | c->raw[at + hdr + s];
            }
            hdr += 8;
        }
        if (masked) {
            if (c->raw_len - at < hdr + 4) {
                break;
            }
            memcpy(mask, c->raw + at + hdr, 4);
            hdr += 4;
        }
        if (c->raw_len - at < hdr + plen) {
            break; /* frame not fully here yet */
        }
        if (opcode == 0x8) {
            c->peer_closed = 1;
        } else if (opcode == 0x9) {
            /* ping: answer with a pong carrying the same payload */
            unsigned char *pl = malloc(plen != 0 ? plen : 1);
            if (pl == NULL) {
                return -1;
            }
            for (i = 0; i < plen; i++) {
                pl[i] = c->raw[at + hdr + i] ^ mask[i & 3];
            }
            conn_send_frame(c, 0xA, pl, (size_t) plen);
            free(pl);
        } else if (opcode <= 0x2) {
            /* text, binary or continuation: the payload joins
             * the stream (fragmentation is invisible at this
             * layer); unmask the appended region when the frame
             * arrived masked. */
            size_t base = c->rx_len;
            if (buf_append(&c->rx, &c->rx_len, &c->rx_cap,
                           c->raw + at + hdr, (size_t) plen) != 0) {
                return -1;
            }
            if (masked) {
                for (i = 0; i < plen; i++) {
                    c->rx[base + i] ^= mask[i & 3];
                }
            }
        }
        /* other control frames (pong) need no action */
        at += hdr + (size_t) plen;
    }
    if (at > 0) {
        memmove(c->raw, c->raw + at, c->raw_len - at);
        c->raw_len -= at;
    }
    return 0;
}

/* Pull more bytes from the transport into the raw buffer.
 * Returns 1 when bytes arrived, 0 on EOF, -EAGAIN when the
 * transport has nothing right now, -1 on error. */
static int conn_pull(tinyc_net_conn *c)
{
    unsigned char chunk[TINYC_NET_RECV_CHUNK];
    long n = tinyc_xport_recv(c->fd, chunk, sizeof(chunk), 0);
    int e = errno;

    if (n > 0) {
        if (buf_append(&c->raw, &c->raw_len, &c->raw_cap,
                       chunk, (size_t) n) != 0) {
            return -1;
        }
        return 1;
    }
    if (n == 0) {
        c->peer_closed = 1;
        return 0;
    }
    /* The transport reports failure as -1 with the reason in
     * errno (the BSD shape the shim's whole face follows);
     * a would-block read is -1/EAGAIN, not a negative code. */
    if (n < 0 && e == EAGAIN) {
        return -EAGAIN;
    }
    return -1;
}

/* Wait until stream bytes are pending or the peer closed.
 * block != 0 waits on the shim's poll; otherwise a single
 * deframe/pull attempt is made. Returns 0 when conn_recv can
 * serve, MBEDTLS_ERR_SSL_WANT_READ, or a net error. */
static int conn_fill(tinyc_net_conn *c, int block)
{
    for (;;) {
        if (conn_deframe(c) != 0) {
            return MBEDTLS_ERR_NET_RECV_FAILED;
        }
        if (c->rx_len > 0 || c->peer_closed) {
            return 0;
        }
        if (block) {
            /* Wait in bounded slices and yield between them:
             * the wait is unbounded overall (the blocking
             * contract), but a single unbounded host wait
             * would park this thread's stack inside one shim
             * call, which the cooperative thread tier cannot
             * schedule around. */
            struct pollfd pfd;
            int pr;
            pfd.fd = c->fd;
            pfd.events = POLLIN;
            pfd.revents = 0;
            pr = tinyc_xport_poll(&pfd, 1, 25);
            if (pr < 0) {
                return MBEDTLS_ERR_NET_POLL_FAILED;
            }
            if (pr == 0) {
                sched_yield();
                continue;
            }
            if (conn_pull(c) == -1) {
                return MBEDTLS_ERR_NET_RECV_FAILED;
            }
        } else {
            int r = conn_pull(c);
            if (r == -EAGAIN) {
                return MBEDTLS_ERR_SSL_WANT_READ;
            }
            if (r == -1) {
                return MBEDTLS_ERR_NET_RECV_FAILED;
            }
            if (conn_deframe(c) != 0) {
                return MBEDTLS_ERR_NET_RECV_FAILED;
            }
            if (c->rx_len > 0 || c->peer_closed) {
                return 0;
            }
            return MBEDTLS_ERR_SSL_WANT_READ;
        }
    }
}

static const char b64tab[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void mbedtls_net_init(mbedtls_net_context *ctx)
{
    ctx->fd = -1;
}

int mbedtls_net_connect(mbedtls_net_context *ctx, const char *host,
                        const char *port, int proto)
{
    struct addrinfo hints, *addr_list, *cur;
    tinyc_net_conn *c;
    int ret = MBEDTLS_ERR_ERROR_CORRUPTION_DETECTED;
    int fd;

    if (proto == MBEDTLS_NET_PROTO_UDP) {
        /* No datagram channel exists on this platform. */
        return MBEDTLS_ERR_NET_SOCKET_FAILED;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    if (tinyc_xport_getaddrinfo(host, port, &hints, &addr_list) != 0) {
        return MBEDTLS_ERR_NET_UNKNOWN_HOST;
    }

    fd = -1;
    for (cur = addr_list; cur != NULL; cur = cur->ai_next) {
        fd = tinyc_xport_socket(cur->ai_family, cur->ai_socktype,
                                cur->ai_protocol);
        if (fd < 0) {
            ret = MBEDTLS_ERR_NET_SOCKET_FAILED;
            continue;
        }
        tinyc_xport_hint(fd, "ws", 0);
        if (tinyc_xport_connect(fd, cur->ai_addr, cur->ai_addrlen) == 0) {
            break;
        }
        tinyc_xport_close(fd);
        fd = -1;
        ret = MBEDTLS_ERR_NET_CONNECT_FAILED;
    }
    tinyc_xport_freeaddrinfo(addr_list);
    if (fd < 0) {
        return ret;
    }

    c = conn_claim(fd);
    if (c == NULL) {
        tinyc_xport_close(fd);
        return MBEDTLS_ERR_NET_SOCKET_FAILED;
    }
    ctx->fd = fd;

    /* The WebSocket opening handshake: the shim terminates the
     * Upgrade on the platform WebSocket it opens for us and
     * answers with a synthetic 101; bytes after the header
     * terminator are the first frame bytes. */
    {
        unsigned char key_raw[16];
        char key[25];
        char req[512];
        int i, n;
        unsigned char resp[2048];
        size_t resp_len = 0, hdr_end = 0;

        if (random_get(key_raw, 16) != 0) {
            memset(key_raw, 0x2d, sizeof(key_raw));
        }
        for (i = 0; i < 16; i += 3) {
            unsigned v = key_raw[i] << 16 |
                         (i + 1 < 16 ? key_raw[i + 1] << 8 : 0) |
                         (i + 2 < 16 ? key_raw[i + 2] : 0);
            key[i / 3 * 4 + 0] = b64tab[(v >> 18) & 63];
            key[i / 3 * 4 + 1] = b64tab[(v >> 12) & 63];
            key[i / 3 * 4 + 2] = i + 1 < 16 ? b64tab[(v >> 6) & 63] : '=';
            key[i / 3 * 4 + 3] = i + 2 < 16 ? b64tab[v & 63] : '=';
        }
        key[24] = '\0';

        n = 0;
        n += snprintf(req + n, sizeof(req) - n,
                      "GET / HTTP/1.1\r\nHost: %s:%s\r\n"
                      "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                      "Sec-WebSocket-Key: %s\r\n"
                      "Sec-WebSocket-Version: 13\r\n\r\n",
                      host, port, key);
        {
            size_t off = 0;
            while (off < (size_t) n) {
                long sent = tinyc_xport_send(fd, req + off,
                                             (size_t) n - off, 0);
                if (sent <= 0) {
                    mbedtls_net_free(ctx);
                    return MBEDTLS_ERR_NET_CONNECT_FAILED;
                }
                off += (size_t) sent;
            }
        }
        while (hdr_end == 0) {
            long got;
            if (resp_len == sizeof(resp)) {
                mbedtls_net_free(ctx);
                return MBEDTLS_ERR_NET_CONNECT_FAILED;
            }
            got = tinyc_xport_recv(fd, resp + resp_len,
                                   sizeof(resp) - resp_len, 0);
            if (got < 0 && errno == EAGAIN) {
                struct pollfd pfd;
                int pr;
                pfd.fd = fd;
                pfd.events = POLLIN;
                pfd.revents = 0;
                pr = tinyc_xport_poll(&pfd, 1, 25);
                if (pr < 0) {
                    mbedtls_net_free(ctx);
                    return MBEDTLS_ERR_NET_CONNECT_FAILED;
                }
                if (pr == 0) {
                    sched_yield();
                }
                continue;
            }
            if (got <= 0) {
                mbedtls_net_free(ctx);
                return MBEDTLS_ERR_NET_CONNECT_FAILED;
            }
            resp_len += (size_t) got;
            for (i = 0; (size_t) i + 3 < resp_len; i++) {
                if (resp[i] == '\r' && resp[i + 1] == '\n' &&
                    resp[i + 2] == '\r' && resp[i + 3] == '\n') {
                    hdr_end = (size_t) i + 4;
                    break;
                }
            }
        }
        if (resp_len < 12 || memcmp(resp + 9, "101", 3) != 0) {
            mbedtls_net_free(ctx);
            return MBEDTLS_ERR_NET_CONNECT_FAILED;
        }
        if (resp_len > hdr_end &&
            buf_append(&c->raw, &c->raw_len, &c->raw_cap,
                       resp + hdr_end, resp_len - hdr_end) != 0) {
            mbedtls_net_free(ctx);
            return MBEDTLS_ERR_NET_CONNECT_FAILED;
        }
    }
    return 0;
}

int mbedtls_net_bind(mbedtls_net_context *ctx, const char *bind_ip,
                     const char *port, int proto)
{
    (void) ctx;
    (void) bind_ip;
    (void) port;
    (void) proto;
    /* The platform has no listening socket: nothing can accept
     * an inbound connection, so a bind can never succeed. */
    return MBEDTLS_ERR_NET_BIND_FAILED;
}

int mbedtls_net_accept(mbedtls_net_context *bind_ctx,
                       mbedtls_net_context *client_ctx,
                       void *client_ip, size_t buf_size, size_t *ip_len)
{
    (void) bind_ctx;
    (void) client_ctx;
    (void) client_ip;
    (void) buf_size;
    (void) ip_len;
    return MBEDTLS_ERR_NET_ACCEPT_FAILED;
}

int mbedtls_net_poll(mbedtls_net_context *ctx, uint32_t rw,
                     uint32_t timeout)
{
    struct pollfd pfd;
    int ret;

    if (ctx->fd < 0) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
    pfd.fd = ctx->fd;
    pfd.events = 0;
    if ((rw & MBEDTLS_NET_POLL_READ) != 0) {
        pfd.events |= POLLIN;
    }
    if ((rw & MBEDTLS_NET_POLL_WRITE) != 0) {
        pfd.events |= POLLOUT;
    }
    pfd.revents = 0;
    ret = tinyc_xport_poll(&pfd, 1, (int) timeout);
    if (ret < 0) {
        return MBEDTLS_ERR_NET_POLL_FAILED;
    }
    if (ret == 0) {
        return 0;
    }
    ret = 0;
    if ((pfd.revents & POLLIN) != 0) {
        ret |= MBEDTLS_NET_POLL_READ;
    }
    if ((pfd.revents & POLLOUT) != 0) {
        ret |= MBEDTLS_NET_POLL_WRITE;
    }
    if ((pfd.revents & (POLLERR | POLLHUP)) != 0 && ret == 0) {
        ret |= MBEDTLS_NET_POLL_READ;
    }
    return ret;
}

int mbedtls_net_set_block(mbedtls_net_context *ctx)
{
    tinyc_net_conn *c;

    if (ctx->fd < 0) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
    c = conn_find(ctx->fd);
    if (c != NULL) {
        c->nonblock = 0;
    }
    return 0;
}

int mbedtls_net_set_nonblock(mbedtls_net_context *ctx)
{
    tinyc_net_conn *c;

    if (ctx->fd < 0) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
    c = conn_find(ctx->fd);
    if (c != NULL) {
        c->nonblock = 1;
    }
    return 0;
}

int mbedtls_net_recv(void *ctx, unsigned char *buf, size_t len)
{
    mbedtls_net_context *net = (mbedtls_net_context *) ctx;
    tinyc_net_conn *c;
    int ret;

    if (net->fd < 0) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
    c = conn_find(net->fd);
    if (c == NULL) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
    ret = conn_fill(c, !c->nonblock);
    if (ret != 0) {
        return ret;
    }
    if (c->rx_len == 0) {
        return 0; /* peer closed: EOF, as upstream's read 0 */
    }
    if (len > c->rx_len) {
        len = c->rx_len;
    }
    memcpy(buf, c->rx, len);
    memmove(c->rx, c->rx + len, c->rx_len - len);
    c->rx_len -= len;
    return (int) len;
}

int mbedtls_net_recv_timeout(void *ctx, unsigned char *buf, size_t len,
                             uint32_t timeout)
{
    mbedtls_net_context *net = (mbedtls_net_context *) ctx;
    tinyc_net_conn *c;
    int ret;

    if (net->fd < 0) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
    c = conn_find(net->fd);
    if (c == NULL) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
    if (c->rx_len == 0 && !c->peer_closed) {
        ret = mbedtls_net_poll(net, MBEDTLS_NET_POLL_READ, timeout);
        if (ret < 0) {
            return ret;
        }
        if ((ret & MBEDTLS_NET_POLL_READ) == 0) {
            return MBEDTLS_ERR_SSL_WANT_READ;
        }
    }
    return mbedtls_net_recv(ctx, buf, len);
}

int mbedtls_net_send(void *ctx, const unsigned char *buf, size_t len)
{
    mbedtls_net_context *net = (mbedtls_net_context *) ctx;
    tinyc_net_conn *c;

    if (net->fd < 0) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
    c = conn_find(net->fd);
    if (c == NULL) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
    if (conn_send_frame(c, 0x2, buf, len) != 0) {
        return MBEDTLS_ERR_NET_SEND_FAILED;
    }
    return (int) len;
}

void mbedtls_net_close(mbedtls_net_context *ctx)
{
    tinyc_net_conn *c;

    if (ctx->fd < 0) {
        return;
    }
    c = conn_find(ctx->fd);
    if (c != NULL) {
        conn_send_frame(c, 0x8, NULL, 0);
        conn_release(c);
    }
    tinyc_xport_close(ctx->fd);
    ctx->fd = -1;
}

void mbedtls_net_shutdown(mbedtls_net_context *ctx)
{
    /* The WebSocket channel has no half-close; shutdown is the
     * same close as upstream's shutdown on an already-closing
     * socket from the TLS layer's point of view. */
    mbedtls_net_close(ctx);
}

void mbedtls_net_free(mbedtls_net_context *ctx)
{
    if (ctx->fd >= 0) {
        mbedtls_net_close(ctx);
    }
    ctx->fd = -1;
}

void mbedtls_net_usleep(unsigned long usec)
{
    unsigned long long start = 0, now = 0, target;

    if (clock_time_get(1, 0, &start) != 0) {
        return;
    }
    target = start + (unsigned long long) usec * 1000ULL;
    for (;;) {
        if (clock_time_get(1, 0, &now) != 0 || now >= target) {
            break;
        }
        sched_yield();
    }
}

#endif /* MBEDTLS_NET_C */
