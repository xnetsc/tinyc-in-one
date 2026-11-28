/* Default libraries battery, part 2: network checks.
   One process hosts three loopback servers on threads (a raw
   HTTP responder, an mbedTLS HTTPS responder and a raw
   WebSocket echo) and drives them with the bundled libcurl:
   HTTP GET and POST, HTTPS GET with certificate verification
   on (and a negative run without the CA), and a WebSocket
   echo round trip. Built with the packaged compiler against
   the staged libraries and run on the target.
   Usage: default_libs_net [base-port]   (default 18231) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
/* Socket and thread portability: the same battery runs on the
   POSIX targets and on Windows (winsock + CreateThread), so
   the platform CI legs execute one identical test program. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET sock_t;
#define sock_close closesocket
#define sock_valid(s) ((s) != INVALID_SOCKET)
#define sleep_ms(ms) Sleep(ms)
typedef HANDLE thread_t;
#define thread_create(th, fn) \
    ((*(th) = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)(fn), \
                           NULL, 0, NULL)) != NULL ? 0 : -1)
#define thread_join(th) (WaitForSingleObject((th), INFINITE), CloseHandle(th))
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
typedef int sock_t;
#define sock_close close
#define sock_valid(s) ((s) >= 0)
#define sleep_ms(ms) usleep((ms) * 1000)
typedef pthread_t thread_t;
#define thread_create(th, fn) pthread_create((th), NULL, (fn), NULL)
#define thread_join(th) pthread_join((th), NULL)
#endif
#include <curl/curl.h>
/* MBEDTLS_ALLOW_PRIVATE_ACCESS exposes ssl.state (the handshake
   state machine position) to this test program, like in
   default_libs_tlsserve.c: when a handshake stalls, the state
   it stalled in is the diagnosis. It only affects this file's
   compilation; the library itself is built without it. */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/pk.h"
#include "default_libs_cert.h"

static int base_port;

/* The server threads bind asynchronously; each sets its
   ready flag once it is listening, and main waits on the
   flags before driving that server. wait_ready returns 0
   (and says so) when a server never becomes ready, so a
   failed check reports the missing server instead of a
   misleading client error. */
static volatile int ready_http, ready_ws, ready_tls;
static int wait_ready(volatile int *flag, const char *name, int port) {
    for (int i = 0; i < 400 && !*flag; i++) sleep_ms(25);
    if (!*flag) {
        printf("server not ready: %s on 127.0.0.1:%d after 10s\n", name, port);
        return 0;
    }
    return 1;
}

/* Millisecond clock for probe sequencing: the CI log merges
   stdout and stderr, so log order alone cannot sequence events
   (the servers print to stderr, the probes to stdout); the
   timestamps can. */
static unsigned long long now_ms(void) {
#ifdef _WIN32
    /* GetTickCount, not GetTickCount64: the bundled headers do
       not declare the 64-bit one. 32-bit milliseconds wrap
       every ~49 days, which cannot matter for ordering events
       inside one battery run. */
    return (unsigned long long)GetTickCount();
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (unsigned long long)tv.tv_sec * 1000ull +
           (unsigned long long)tv.tv_usec / 1000ull;
#endif
}

/* ---------------- raw HTTP server ---------------- */
static sock_t listen_on(int port) {
    sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof(one));
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((unsigned short)port);
    if (bind(fd, (struct sockaddr *)&a, sizeof(a)) || listen(fd, 4)) {
#ifdef _WIN32
        fprintf(stderr, "listen_on: port %d bind/listen failed: WSA error %d\n",
                port, WSAGetLastError());
#else
        fprintf(stderr, "listen_on: port %d bind/listen failed: %s\n",
                port, strerror(errno));
#endif
        exit(1);
    }
    fprintf(stderr, "listening on 127.0.0.1:%d\n", port);
    /* Report the address the socket actually bound to, not just
       the requested one: if the bind landed elsewhere (wrong
       byte order, wrong address family) the log line above
       would still claim the requested port. */
    {
        struct sockaddr_in actual;
#ifdef _WIN32
        int alen = sizeof(actual);
#else
        socklen_t alen = sizeof(actual);
#endif
        if (getsockname(fd, (struct sockaddr *)&actual, &alen) == 0) {
            const unsigned char *b = (const unsigned char *)&actual.sin_addr;
            fprintf(stderr, "listening actual %u.%u.%u.%u:%d\n",
                    b[0], b[1], b[2], b[3], ntohs(actual.sin_port));
        }
    }
    return fd;
}

static int read_until(sock_t fd, char *buf, int cap, const char *end) {
    int n = 0;
    buf[0] = 0;
    while (n < cap - 1) {
        int r = (int)recv(fd, buf + n, 1, 0);
        if (r <= 0) break;
        n += r;
        buf[n] = 0;
        if (strstr(buf, end)) break;
    }
    return n;
}

static void *http_server(void *arg) {
    sock_t lfd = listen_on(base_port);
    ready_http = 1;
    for (int i = 0; i < 2; i++) {           /* one GET, one POST */
        sock_t fd = accept(lfd, NULL, NULL);
        if (!sock_valid(fd)) {
#ifdef _WIN32
            fprintf(stderr, "http server: accept failed: WSA error %d\n",
                    WSAGetLastError());
#else
            fprintf(stderr, "http server: accept failed: %s\n", strerror(errno));
#endif
            return NULL;
        }
        /* Connection count and time: the nb probe's connect is
           refused (SO_ERROR 10061) only if this listener is
           already closed, which happens after 2 served
           connections -- so the count at probe time decides
           whether the probe hit a live or a closed listener. */
        fprintf(stderr, "http server: accepted conn #%d at t=%llu ms\n",
                i + 1, now_ms());
        static char buf[8192];
        int n = read_until(fd, buf, sizeof(buf), "\r\n\r\n");
        int clen = 0;
        const char *cl = strstr(buf, "Content-Length:");
        if (cl) clen = atoi(cl + 15);
        while (n - (int)(strstr(buf, "\r\n\r\n") - buf) - 4 < clen) {
            int r = (int)recv(fd, buf + n, sizeof(buf) - 1 - n, 0);
            if (r <= 0) break;
            n += r;
            buf[n] = 0;
        }
        const char *body = strstr(buf, "\r\n\r\n") + 4;
        char resp[8192];
        int rn;
        if (!strncmp(buf, "POST", 4))
            rn = snprintf(resp, sizeof(resp),
                          "HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n%s",
                          clen, body);
        else
            rn = snprintf(resp, sizeof(resp),
                          "HTTP/1.1 200 OK\r\nContent-Length: 14\r\n\r\n"
                          "tinyc-http-ok\n");
        send(fd, resp, rn, 0);
        sock_close(fd);
    }
    fprintf(stderr, "http server: served 2, closing listener at t=%llu ms\n",
            now_ms());
    sock_close(lfd);
    return NULL;
}

/* ---------------- WebSocket echo server ---------------- */

/* The Sec-WebSocket-Accept value needs SHA-1 + base64; both
   come from the bundled mbedTLS. */
#include "mbedtls/sha1.h"
#include "mbedtls/base64.h"
static void *ws_server(void *arg) {
    sock_t lfd = listen_on(base_port + 2);
    ready_ws = 1;
    sock_t fd = accept(lfd, NULL, NULL);
    if (!sock_valid(fd)) {
#ifdef _WIN32
        fprintf(stderr, "ws server: accept failed: WSA error %d\n",
                WSAGetLastError());
#else
        fprintf(stderr, "ws server: accept failed: %s\n", strerror(errno));
#endif
        return NULL;
    }
    fprintf(stderr, "ws server: accepted conn at t=%llu ms\n", now_ms());
    static char buf[8192];
    read_until(fd, buf, sizeof(buf), "\r\n\r\n");
    char key[128] = { 0 };
    const char *k = strstr(buf, "Sec-WebSocket-Key:");
    if (k) sscanf(k + 18, "%127s", key);
    char acc_in[256];
    snprintf(acc_in, sizeof(acc_in), "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
    unsigned char digest[20];
    mbedtls_sha1((const unsigned char *)acc_in, strlen(acc_in), digest);
    unsigned char accept[64];
    size_t alen = 0;
    mbedtls_base64_encode(accept, sizeof(accept), &alen, digest, 20);
    accept[alen] = 0;
    char resp[512];
    int rn = snprintf(resp, sizeof(resp),
                      "HTTP/1.1 101 Switching Protocols\r\n"
                      "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                      "Sec-WebSocket-Accept: %s\r\n\r\n", (char *)accept);
    send(fd, resp, rn, 0);
    /* one masked text frame in, one unmasked frame out */
    unsigned char h[2];
    if (recv(fd, h, 2, MSG_WAITALL) != 2) { sock_close(fd); return NULL; }
    int op = h[0] & 0x0f;
    int masked = h[1] & 0x80;
    unsigned long len = h[1] & 0x7f;
    if (len == 126) {
        unsigned char e[2];
        recv(fd, e, 2, MSG_WAITALL);
        len = (e[0] << 8) | e[1];
    }
    unsigned char mask[4] = { 0 };
    if (masked) recv(fd, mask, 4, MSG_WAITALL);
    static unsigned char payload[4096];
    if (len > sizeof(payload)) len = sizeof(payload);
    if (recv(fd, payload, (int)len, MSG_WAITALL) < 0) { sock_close(fd); return NULL; }
    for (unsigned long i = 0; i < len; i++) payload[i] ^= mask[i % 4];
    unsigned char oh[4];
    oh[0] = 0x80 | op;
    int hn = 2;
    if (len < 126) oh[1] = (unsigned char)len;
    else { oh[1] = 126; oh[2] = (len >> 8) & 0xff; oh[3] = len & 0xff; hn = 4; }
    send(fd, oh, hn, 0);
    send(fd, payload, (int)len, 0);
    sock_close(fd);
    sock_close(lfd);
    return NULL;
}

/* ---------------- HTTPS server (mbedTLS) ---------------- */
/* Stall observability for the TLS server thread, mirroring
   default_libs_tlsserve.c. The macOS CI legs hung for 2h19m
   inside this server's first handshake with no output at all
   past the listening line: the handshake was one monolithic
   mbedtls_ssl_handshake() call on a blocking socket with no
   timeout anywhere, so a peer (or a computation) that stopped
   mid-handshake left both sides waiting forever and the log
   could not even say which side stopped, or where. The pieces
   below keep the success path identical and make a stall
   bounded and self-describing:
   - every stage and every bio call prints to stderr (the
     server channel; stderr is unbuffered, so the lines survive
     a kill, unlike this process's block-buffered stdout);
   - the handshake runs as single steps, printing the state
     before each step, so the last printed state is the state
     the stall is in;
   - the accepted socket carries 20 s receive/send timeouts,
     so a blocking bio call returns instead of waiting forever;
   - the step loop has a step cap and a 45 s wall-clock bound;
   - a SIGALRM watchdog (POSIX) armed for the TLS phase dumps
     the stage, the handshake state and the last bio action,
     then exits, in case a single step itself never returns
     (a pure-computation stall no loop check can interrupt). */
static const char *tls_state_name(int s) {
    switch (s) {
    case MBEDTLS_SSL_HELLO_REQUEST: return "HELLO_REQUEST";
    case MBEDTLS_SSL_CLIENT_HELLO: return "CLIENT_HELLO";
    case MBEDTLS_SSL_SERVER_HELLO: return "SERVER_HELLO";
    case MBEDTLS_SSL_SERVER_CERTIFICATE: return "SERVER_CERTIFICATE";
    case MBEDTLS_SSL_SERVER_KEY_EXCHANGE: return "SERVER_KEY_EXCHANGE";
    case MBEDTLS_SSL_CERTIFICATE_REQUEST: return "CERTIFICATE_REQUEST";
    case MBEDTLS_SSL_SERVER_HELLO_DONE: return "SERVER_HELLO_DONE";
    case MBEDTLS_SSL_CLIENT_CERTIFICATE: return "CLIENT_CERTIFICATE";
    case MBEDTLS_SSL_CLIENT_KEY_EXCHANGE: return "CLIENT_KEY_EXCHANGE";
    case MBEDTLS_SSL_CERTIFICATE_VERIFY: return "CERTIFICATE_VERIFY";
    case MBEDTLS_SSL_CLIENT_CHANGE_CIPHER_SPEC: return "CLIENT_CHANGE_CIPHER_SPEC";
    case MBEDTLS_SSL_CLIENT_FINISHED: return "CLIENT_FINISHED";
    case MBEDTLS_SSL_SERVER_CHANGE_CIPHER_SPEC: return "SERVER_CHANGE_CIPHER_SPEC";
    case MBEDTLS_SSL_SERVER_FINISHED: return "SERVER_FINISHED";
    case MBEDTLS_SSL_FLUSH_BUFFERS: return "FLUSH_BUFFERS";
    case MBEDTLS_SSL_HANDSHAKE_WRAPUP: return "HANDSHAKE_WRAPUP";
    case MBEDTLS_SSL_NEW_SESSION_TICKET: return "NEW_SESSION_TICKET";
    case MBEDTLS_SSL_SERVER_HELLO_VERIFY_REQUEST_SENT: return "SERVER_HELLO_VERIFY_REQUEST_SENT";
    case MBEDTLS_SSL_HELLO_RETRY_REQUEST: return "HELLO_RETRY_REQUEST";
    case MBEDTLS_SSL_ENCRYPTED_EXTENSIONS: return "ENCRYPTED_EXTENSIONS";
    case MBEDTLS_SSL_END_OF_EARLY_DATA: return "END_OF_EARLY_DATA";
    case MBEDTLS_SSL_CLIENT_CERTIFICATE_VERIFY: return "CLIENT_CERTIFICATE_VERIFY";
    case MBEDTLS_SSL_CLIENT_CCS_AFTER_SERVER_FINISHED: return "CLIENT_CCS_AFTER_SERVER_FINISHED";
    case MBEDTLS_SSL_CLIENT_CCS_BEFORE_2ND_CLIENT_HELLO: return "CLIENT_CCS_BEFORE_2ND_CLIENT_HELLO";
    case MBEDTLS_SSL_SERVER_CCS_AFTER_SERVER_HELLO: return "SERVER_CCS_AFTER_SERVER_HELLO";
    case MBEDTLS_SSL_CLIENT_CCS_AFTER_CLIENT_HELLO: return "CLIENT_CCS_AFTER_CLIENT_HELLO";
    case MBEDTLS_SSL_SERVER_CCS_AFTER_HELLO_RETRY_REQUEST: return "SERVER_CCS_AFTER_HELLO_RETRY_REQUEST";
    case MBEDTLS_SSL_HANDSHAKE_OVER: return "HANDSHAKE_OVER";
    case MBEDTLS_SSL_TLS1_3_NEW_SESSION_TICKET: return "TLS1_3_NEW_SESSION_TICKET";
    case MBEDTLS_SSL_TLS1_3_NEW_SESSION_TICKET_FLUSH: return "TLS1_3_NEW_SESSION_TICKET_FLUSH";
    default: return "UNKNOWN";
    }
}

static volatile const char *tls_stage = "start";
static volatile const char *tls_hs_state_name = "-";
static volatile const char *tls_last_bio = "none";
static volatile int tls_last_bio_ret = 0;
#ifndef _WIN32
#include <signal.h>
static void tls_watchdog(int sig) {
    (void) sig;
    char buf[320];
    int n = snprintf(buf, sizeof(buf),
        "tls server: STUCK at %s after 75s (handshake state=%s, last bio %s ret=%d)\n",
        tls_stage, tls_hs_state_name, tls_last_bio, tls_last_bio_ret);
    if (n > 0) { ssize_t w = write(2, buf, (size_t) n); (void) w; }
    _exit(2);
}
#endif

/* Logging bio wrappers: a recv entry with no return means the
   read itself is blocked; a send entry with no return means
   the write is. The last action is kept for the watchdog and
   the timeout report. */
static int srv_recv(void *ctx, unsigned char *buf, size_t len) {
    int fd = ((mbedtls_net_context *) ctx)->fd;
    int ret;
    fprintf(stderr, "tls server: bio recv: fd=%d len=%lu\n",
            fd, (unsigned long) len);
    ret = mbedtls_net_recv(ctx, buf, len);
    fprintf(stderr, "tls server: bio recv: fd=%d ret=%d first=0x%02x\n",
            fd, ret, ret > 0 ? buf[0] : 0);
    tls_last_bio = "recv"; tls_last_bio_ret = ret;
    return ret;
}
static int srv_send(void *ctx, const unsigned char *buf, size_t len) {
    int fd = ((mbedtls_net_context *) ctx)->fd;
    int ret;
    fprintf(stderr, "tls server: bio send: fd=%d len=%lu\n",
            fd, (unsigned long) len);
    ret = mbedtls_net_send(ctx, buf, len);
    fprintf(stderr, "tls server: bio send: fd=%d ret=%d\n", fd, ret);
    tls_last_bio = "send"; tls_last_bio_ret = ret;
    return ret;
}

/* Bound every blocking call on the accepted socket (see the
   block comment above): a stalled read/write returns an error
   after 20 s instead of waiting forever. */
static void bound_socket_timeouts(mbedtls_net_context *ctx) {
#ifdef _WIN32
    DWORD ms = 20000;
    setsockopt(ctx->fd, SOL_SOCKET, SO_RCVTIMEO,
               (const char *)&ms, sizeof(ms));
    setsockopt(ctx->fd, SOL_SOCKET, SO_SNDTIMEO,
               (const char *)&ms, sizeof(ms));
#else
    struct timeval tv;
    tv.tv_sec = 20; tv.tv_usec = 0;
    setsockopt(ctx->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(ctx->fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
}

static void *https_server(void *arg) {
    mbedtls_net_context listen_fd, client_fd;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt srvcert;
    mbedtls_pk_context pkey;
    int ret;
    mbedtls_net_init(&listen_fd); mbedtls_net_init(&client_fd);
    mbedtls_ssl_init(&ssl); mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&srvcert); mbedtls_pk_init(&pkey);
    mbedtls_entropy_init(&entropy); mbedtls_ctr_drbg_init(&ctr_drbg);
    char port[8];
    snprintf(port, sizeof(port), "%d", base_port + 1);
    tls_stage = "seed";
    if (mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy, NULL, 0)) {
        fprintf(stderr, "tls server: ctr_drbg seed failed\n");
        return NULL;
    }
    if (mbedtls_x509_crt_parse(&srvcert, (const unsigned char *)TEST_SRV_CERT_PEM,
                               strlen(TEST_SRV_CERT_PEM) + 1)) {
        fprintf(stderr, "tls server: cert parse failed\n");
        return NULL;
    }
    if (mbedtls_pk_parse_key(&pkey, (const unsigned char *)TEST_SRV_KEY_PEM,
                             strlen(TEST_SRV_KEY_PEM) + 1, NULL, 0,
                             mbedtls_ctr_drbg_random, &ctr_drbg)) {
        fprintf(stderr, "tls server: key parse failed\n");
        return NULL;
    }
    tls_stage = "bind";
    if (mbedtls_net_bind(&listen_fd, "127.0.0.1", port, MBEDTLS_NET_PROTO_TCP)) {
        fprintf(stderr, "tls server: bind failed on 127.0.0.1:%s\n", port);
        return NULL;
    }
    fprintf(stderr, "listening on 127.0.0.1:%s (tls)\n", port);
    ready_tls = 1;
    if (mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_SERVER,
                                    MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT)) {
        fprintf(stderr, "tls server: config defaults failed\n");
        return NULL;
    }
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &ctr_drbg);
    mbedtls_ssl_conf_ca_chain(&conf, srvcert.next, NULL);
    if (mbedtls_ssl_conf_own_cert(&conf, &srvcert, &pkey)) {
        fprintf(stderr, "tls server: own cert failed\n");
        return NULL;
    }
    /* Two connections: the verified GET, then the no-CA run
       whose handshake the client aborts (accept either a clean
       response or a handshake failure on the second one). */
    for (int conn = 0; conn < 2; conn++) {
        mbedtls_net_init(&client_fd);
        mbedtls_ssl_init(&ssl);
        if (mbedtls_ssl_setup(&ssl, &conf)) {
            fprintf(stderr, "tls server: ssl setup failed\n");
            return NULL;
        }
        tls_stage = "accept";
        if (mbedtls_net_accept(&listen_fd, &client_fd, NULL, 0, NULL)) {
            fprintf(stderr, "tls server: accept failed\n");
            return NULL;
        }
        fprintf(stderr, "tls server: accepted conn #%d at t=%llu ms\n",
                conn + 1, now_ms());
        bound_socket_timeouts(&client_fd);
        mbedtls_ssl_set_bio(&ssl, &client_fd, srv_send, srv_recv, NULL);
        /* Single-step handshake loop (mbedtls_ssl_handshake()
           is exactly this loop without the prints): the state
           printed before each step names the state a stall is
           in, and the step cap + wall-clock bound turn an
           unbounded wait into a reported failure. A step that
           itself never returns is caught by the socket
           timeouts (for an I/O-blocked step) or the watchdog
           (for a computation-blocked one). */
        tls_stage = "handshake";
        {
            unsigned long long hs_start = now_ms();
            long hs_steps = 0;
            int hs_timeout = 0;
            ret = -1;
            while (ssl.state != MBEDTLS_SSL_HANDSHAKE_OVER) {
                tls_hs_state_name = tls_state_name(ssl.state);
                fprintf(stderr, "tls server: handshake step: state=%s\n",
                        tls_hs_state_name);
                ret = mbedtls_ssl_handshake_step(&ssl);
                hs_steps++;
                if (ret != 0 && ret != MBEDTLS_ERR_SSL_WANT_READ &&
                    ret != MBEDTLS_ERR_SSL_WANT_WRITE)
                    break;
                if (hs_steps > 10000 || now_ms() - hs_start > 45000) {
                    fprintf(stderr,
                        "tls server: handshake TIMEOUT: state=%s steps=%ld "
                        "elapsed=%llu ms last bio %s ret=%d\n",
                        tls_hs_state_name, hs_steps,
                        now_ms() - hs_start, tls_last_bio, tls_last_bio_ret);
                    hs_timeout = 1;
                    break;
                }
            }
            if (hs_timeout) ret = -1;
            if (ssl.state == MBEDTLS_SSL_HANDSHAKE_OVER) {
                fprintf(stderr, "tls server: handshake ok: %s (steps=%ld)\n",
                        mbedtls_ssl_get_version(&ssl), hs_steps);
                ret = 0;
            }
        }
        if (ret != 0) {         /* aborted handshake: expected on conn 2 */
            fprintf(stderr, "tls server: handshake failed: conn #%d ret=%d\n",
                    conn + 1, ret);
            mbedtls_ssl_free(&ssl);
            mbedtls_net_free(&client_fd);
            continue;
        }
        tls_stage = "read";
        unsigned char rbuf[2048];
        do { ret = mbedtls_ssl_read(&ssl, rbuf, sizeof(rbuf) - 1); }
        while (ret == MBEDTLS_ERR_SSL_WANT_READ);
        if (ret <= 0) {
            fprintf(stderr, "tls server: read failed: ret=%d\n", ret);
            return NULL;
        }
        static const char resp[] =
            "HTTP/1.1 200 OK\r\nContent-Length: 13\r\n\r\ntinyc-tls-ok\n";
        const unsigned char *p = (const unsigned char *)resp;
        size_t left = sizeof(resp) - 1;
        tls_stage = "write";
        while (left) {
            ret = mbedtls_ssl_write(&ssl, p, left);
            if (ret == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (ret < 0) return NULL;
            p += ret; left -= (size_t)ret;
        }
        mbedtls_ssl_close_notify(&ssl);
        mbedtls_ssl_free(&ssl);
        mbedtls_net_free(&client_fd);
    }
    return NULL;
}

/* ---------------- libcurl client checks ---------------- */
static char cbuf[8192];
static size_t clen;
static size_t wr(void *p, size_t sz, size_t nm, void *u) {
    size_t n = sz * nm;
    memcpy(cbuf + clen, p, n);
    clen += n;
    cbuf[clen] = 0;
    return n;
}

/* Debug callback for the libcurl checks: everything libcurl
   reports (infof and, when the trace features are enabled via
   curl_global_trace, the connection-filter traces) arrives here
   as CURLINFO_TEXT and is written to stderr with a millisecond
   timestamp, so the internal trajectory of a connect -- which
   step ran, which step never reported back, and how long the
   gaps between steps were -- is in the log in event order. */
static int curl_debug_cb(CURL *handle, curl_infotype type,
                         char *data, size_t size, void *userdata) {
    (void)handle; (void)userdata;
    if (type == CURLINFO_TEXT) {
        fprintf(stderr, "[%llu ms] curl: %.*s", now_ms(),
                (int)size, data);
        if (size && data[size - 1] != '\n') fputc('\n', stderr);
        fflush(stderr);
    }
    return 0;
}

static int check_http(void) {
    char url[64];
    char errbuf[CURL_ERROR_SIZE];
    CURL *c = curl_easy_init();
    if (!c) { printf("curl: init failed\n"); return 1; }
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, wr);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(c, CURLOPT_DEBUGFUNCTION, curl_debug_cb);
    /* Verbose connect trace: on the Windows runner the GET fails
       with rc 7 while a raw socket connect to the same port
       succeeds, so the failure is inside libcurl's connect path;
       the trace shows which step stalls or fails there. */
    curl_easy_setopt(c, CURLOPT_VERBOSE, 1L);
    errbuf[0] = 0;
    clen = 0; cbuf[0] = 0;
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/hello", base_port);
    curl_easy_setopt(c, CURLOPT_URL, url);
    CURLcode rc = curl_easy_perform(c);
    if (rc != CURLE_OK) {
        printf("curl: GET failed: %s (%d)%s%s\n", curl_easy_strerror(rc),
               (int)rc, errbuf[0] ? ": " : "", errbuf);
        return 1;
    }
    if (!strstr(cbuf, "tinyc-http-ok")) { printf("curl: GET body: %s\n", cbuf); return 1; }
    clen = 0; cbuf[0] = 0;
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/echo", base_port);
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, "ping=42");
    errbuf[0] = 0;
    rc = curl_easy_perform(c);
    if (rc != CURLE_OK) {
        printf("curl: POST failed: %s (%d)%s%s\n", curl_easy_strerror(rc),
               (int)rc, errbuf[0] ? ": " : "", errbuf);
        return 1;
    }
    if (!strstr(cbuf, "ping=42")) { printf("curl: POST body: %s\n", cbuf); return 1; }
    curl_easy_cleanup(c);
    printf("curl: http GET and POST ok\n");
    return 0;
}

static int check_https(const char *cafile) {
    char url[64];
    char errbuf[CURL_ERROR_SIZE];
    snprintf(url, sizeof(url), "https://127.0.0.1:%d/", base_port + 1);
    CURL *c = curl_easy_init();
    if (!c) { printf("curl: init failed\n"); return 1; }
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, wr);
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_CAINFO, cafile);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
    /* Verbose trace + generous timeouts: this check used to
       run with neither, so a handshake that stopped midway
       waited inside curl_easy_perform forever with no output
       (the macOS legs hung 2h19m). The trace goes to stderr
       (unbuffered, survives a kill) and shows how far the
       handshake got; the timeouts bound the wait. Both values
       are far above a loopback handshake's milliseconds, so
       the success path is unchanged. */
    curl_easy_setopt(c, CURLOPT_VERBOSE, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 10000L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 60000L);
    errbuf[0] = 0;
    clen = 0; cbuf[0] = 0;
    CURLcode rc = curl_easy_perform(c);
    if (rc != CURLE_OK) {
        printf("curl: HTTPS failed: %s (%d)%s%s\n", curl_easy_strerror(rc),
               (int)rc, errbuf[0] ? ": " : "", errbuf);
        return 1;
    }
    if (!strstr(cbuf, "tinyc-tls-ok")) { printf("curl: HTTPS body: %s\n", cbuf); return 1; }
    curl_easy_cleanup(c);
    /* Negative: without the test CA the same server must be
       rejected (verification stays on). */
    c = curl_easy_init();
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, wr);
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 10000L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 60000L);
    rc = curl_easy_perform(c);
    curl_easy_cleanup(c);
    if (rc == CURLE_OK) {
        printf("curl: HTTPS without CA unexpectedly succeeded\n");
        return 1;
    }
    printf("curl: https GET with verification ok, no-CA rejected\n");
    return 0;
}

static int check_ws(void) {
    char url[64];
    char errbuf[CURL_ERROR_SIZE];
    snprintf(url, sizeof(url), "ws://127.0.0.1:%d/", base_port + 2);
    CURL *c = curl_easy_init();
    if (!c) { printf("curl: init failed\n"); return 1; }
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_CONNECT_ONLY, 2L);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
    errbuf[0] = 0;
    CURLcode crc = curl_easy_perform(c);
    if (crc != CURLE_OK) {
        printf("curl: ws connect failed: %s (%d)%s%s\n", curl_easy_strerror(crc),
               (int)crc, errbuf[0] ? ": " : "", errbuf);
        return 1;
    }
    const char *msg = "tinyc-ws-ping";
    size_t sent = 0;
    crc = curl_ws_send(c, msg, strlen(msg), &sent, 0, CURLWS_TEXT);
    if (crc != CURLE_OK) {
        printf("curl: ws send failed: %s (%d)%s%s\n", curl_easy_strerror(crc),
               (int)crc, errbuf[0] ? ": " : "", errbuf);
        return 1;
    }
    curl_socket_t sock;
    curl_easy_getinfo(c, CURLINFO_ACTIVESOCKET, &sock);
    char buf[256];
    size_t nread = 0;
    const struct curl_ws_frame *meta = NULL;
    CURLcode rc = CURLE_AGAIN;
    for (int i = 0; i < 100 && rc == CURLE_AGAIN; i++) {
        /* Wait briefly for readability between recv retries. */
        fd_set rfds;
        struct timeval tv = { 0, 100000 };
        FD_ZERO(&rfds);
        FD_SET((int)sock, &rfds);
        select((int)sock + 1, &rfds, NULL, NULL, &tv);
        rc = curl_ws_recv(c, buf, sizeof(buf) - 1, &nread, &meta);
    }
    if (rc != CURLE_OK) {
        printf("curl: ws recv failed: %s (%d)%s%s\n", curl_easy_strerror(rc),
               (int)rc, errbuf[0] ? ": " : "", errbuf);
        return 1;
    }
    buf[nread] = 0;
    if (strcmp(buf, msg)) { printf("curl: ws echo was: %s\n", buf); return 1; }
    curl_easy_cleanup(c);
    printf("curl: websocket echo ok\n");
    return 0;
}

/* A plain socket connect to the HTTP port, run only after the
   libcurl GET has failed: it separates "the server is not
   reachable on this port" from "libcurl's connect path is
   broken". A minimal well-formed GET is sent so the server's
   read path sees a complete request (a bare connect-and-close
   would leave it parsing an empty buffer). */
static void probe_raw_connect(void) {
    sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (!sock_valid(fd)) { printf("raw connect: socket failed\n"); return; }
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((unsigned short)base_port);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) {
#ifdef _WIN32
        printf("raw connect: failed, WSA error %d\n", WSAGetLastError());
#else
        printf("raw connect: failed, errno %d (%s)\n", errno, strerror(errno));
#endif
        sock_close(fd);
        return;
    }
    static const char req[] = "GET /probe HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
    send(fd, req, (int)sizeof(req) - 1, 0);
    char rbuf[256];
    int rn = (int)recv(fd, rbuf, sizeof(rbuf) - 1, 0);
    if (rn > 0) {
        rbuf[rn] = 0;
        printf("raw connect: ok, server replied: %.40s\n", rbuf);
    } else {
        printf("raw connect: ok, no reply\n");
    }
    sock_close(fd);
}

/* Replicate libcurl's connect steps with plain socket calls:
   non-blocking connect, select for writability, then SO_ERROR.
   The raw blocking connect above can pass while this one fails,
   which is exactly the difference between "the server is
   reachable" and "libcurl's non-blocking connect path works";
   each step prints its own result so the log shows where the
   path breaks. Runs on every platform so the probe itself is
   exercised by the local battery too. */

/* Read the pending connect error off the socket: after a wait
   timeout the error is the only authority on whether the
   connect is merely slow or already failed, and with what
   code. On Windows the value is a Winsock code (10061 =
   refused, 10060 = timed out, 10054 = reset); elsewhere it
   is an errno. */
static void print_so_error(sock_t fd) {
    int soerr = 0;
#ifdef _WIN32
    int olen = sizeof(soerr);
#else
    socklen_t olen = sizeof(soerr);
#endif
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&soerr, &olen) != 0) {
#ifdef _WIN32
        printf("nb connect: getsockopt SO_ERROR failed, WSA error %d\n",
               WSAGetLastError());
#else
        printf("nb connect: getsockopt SO_ERROR failed, errno %d (%s)\n",
               errno, strerror(errno));
#endif
        return;
    }
#ifdef _WIN32
    printf("nb connect: SO_ERROR=%d\n", soerr);
#else
    printf("nb connect: SO_ERROR=%d (%s)\n", soerr, strerror(soerr));
#endif
    fflush(stdout);
}

static void probe_nb_connect(void) {
    sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (!sock_valid(fd)) {
#ifdef _WIN32
        printf("nb connect: socket failed, WSA error %d\n", WSAGetLastError());
#else
        printf("nb connect: socket failed, errno %d (%s)\n",
               errno, strerror(errno));
#endif
        return;
    }
#ifdef _WIN32
    /* The WSAPoll event constants are the Winsock numbering, not
       the BSD poll(2) numbering: print what this binary was built
       with so the revents decode below is self-evidencing and no
       reader has to guess which numbering applies. */
    printf("nb connect: WSAPoll constants: POLLIN=0x%x POLLPRI=0x%x "
           "POLLOUT=0x%x POLLERR=0x%x POLLHUP=0x%x POLLNVAL=0x%x\n",
           (unsigned)POLLIN, (unsigned)POLLPRI, (unsigned)POLLOUT,
           (unsigned)POLLERR, (unsigned)POLLHUP, (unsigned)POLLNVAL);
    fflush(stdout);
#endif
#ifdef _WIN32
    u_long nb = 1;
    if (ioctlsocket(fd, FIONBIO, &nb) != 0) {
        printf("nb connect: ioctlsocket failed, WSA error %d\n",
               WSAGetLastError());
        sock_close(fd);
        return;
    }
#else
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) != 0) {
        printf("nb connect: fcntl O_NONBLOCK failed, errno %d (%s)\n",
               errno, strerror(errno));
        sock_close(fd);
        return;
    }
#endif
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((unsigned short)base_port);
    int rc = connect(fd, (struct sockaddr *)&a, sizeof(a));
    if (rc == 0) {
        printf("nb connect: connected immediately\n");
        sock_close(fd);
        return;
    }
#ifdef _WIN32
    int cerr = WSAGetLastError();
    if (cerr != WSAEWOULDBLOCK) {
        printf("nb connect: connect failed at once, WSA error %d\n", cerr);
        sock_close(fd);
        return;
    }
#else
    if (errno != EINPROGRESS) {
        printf("nb connect: connect failed at once, errno %d (%s)\n",
               errno, strerror(errno));
        sock_close(fd);
        return;
    }
#endif
#ifdef _WIN32
    printf("nb connect: connect in progress (WSAEWOULDBLOCK), t=%llu ms\n",
           now_ms());
#else
    printf("nb connect: connect in progress (EINPROGRESS), t=%llu ms\n",
           now_ms());
#endif
    fflush(stdout);
    /* Wait for writability with select; on a timeout the
       pending connect error (print_so_error) is the authority
       on whether the connect is merely slow or already
       failed. */
    fd_set wfds;
    struct timeval tv = { 5, 0 };
    FD_ZERO(&wfds);
    FD_SET(fd, &wfds);
#ifdef _WIN32
    /* Winsock select reads the socket handles out of the
       fd_set: this pre-select fd_count is the authority on
       whether the macro registered the socket. select()
       rewrites the sets in place and empties them on a
       timeout, so a fd_count read after it returns is 0 by
       design and says nothing about FD_SET. */
    printf("nb connect: socket=%lld fd_count=%u t=%llu ms\n",
           (long long)fd, wfds.fd_count, now_ms());
    fflush(stdout);
#endif
    rc = select((int)fd + 1, NULL, &wfds, NULL, &tv);
    if (rc == 0) {
#ifdef _WIN32
        printf("nb connect: select timed out after 5s (not writable), "
               "WSA error %d, FD_ISSET=%d, t=%llu ms\n",
               WSAGetLastError(), FD_ISSET(fd, &wfds) != 0, now_ms());
        /* Same socket, other wait primitive: if WSAPoll reports
           it writable, select itself is the broken step; if it
           also times out, the non-blocking connect never
           completes and the fault is below select. The revents
           bits are decoded with the Winsock values (not the
           BSD poll(2) numbering): POLLERR 0x0001, POLLHUP
           0x0002, POLLOUT 0x0010, POLLIN 0x0300, POLLPRI
           0x0400, POLLNVAL 0x0004 -- so 0x13 is
           POLLOUT|POLLERR|POLLHUP, a refused connect, not a
           readable one. */
        {
            WSAPOLLFD pfd;
            pfd.fd = fd;
            pfd.events = POLLOUT;
            pfd.revents = 0;
            int prc = WSAPoll(&pfd, 1, 5000);
            printf("nb connect: WSAPoll on same socket: rc=%d revents=0x%x, "
                   "WSA error %d, t=%llu ms\n", prc, (unsigned)pfd.revents,
                   WSAGetLastError(), now_ms());
            printf("nb connect: WSAPoll revents 0x%x:",
                   (unsigned)pfd.revents);
            if (pfd.revents & POLLIN) printf(" POLLIN");
            if (pfd.revents & POLLPRI) printf(" POLLPRI");
            if (pfd.revents & POLLOUT) printf(" POLLOUT");
            if (pfd.revents & POLLERR) printf(" POLLERR");
            if (pfd.revents & POLLHUP) printf(" POLLHUP");
            if (pfd.revents & POLLNVAL) printf(" POLLNVAL");
            printf("\n");
        }
        fflush(stdout);
        /* The wait primitives disagree (select: nothing in 5 s;
           WSAPoll: events pending), so the pending error is the
           authority: it says whether the connect failed, and
           with what code, or is still in progress (SO_ERROR 0). */
        print_so_error(fd);
#else
        printf("nb connect: select timed out after 5s (not writable)\n");
        print_so_error(fd);
#endif
        sock_close(fd);
        return;
    }
    if (rc < 0) {
#ifdef _WIN32
        printf("nb connect: select failed, WSA error %d\n", WSAGetLastError());
#else
        printf("nb connect: select failed, errno %d (%s)\n",
               errno, strerror(errno));
#endif
        sock_close(fd);
        return;
    }
#ifdef _WIN32
    printf("nb connect: select rc=%d FD_ISSET=%d\n",
           rc, FD_ISSET(fd, &wfds) != 0);
    fflush(stdout);
#endif
    int soerr = 0;
#ifdef _WIN32
    int olen = sizeof(soerr);
#else
    socklen_t olen = sizeof(soerr);
#endif
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&soerr, &olen) != 0) {
#ifdef _WIN32
        printf("nb connect: getsockopt SO_ERROR failed, WSA error %d\n",
               WSAGetLastError());
#else
        printf("nb connect: getsockopt SO_ERROR failed, errno %d (%s)\n",
               errno, strerror(errno));
#endif
        sock_close(fd);
        return;
    }
    if (soerr != 0) {
#ifdef _WIN32
        printf("nb connect: writable but SO_ERROR=%d\n", soerr);
#else
        printf("nb connect: writable but SO_ERROR=%d (%s)\n",
               soerr, strerror(soerr));
#endif
    } else {
        printf("nb connect: ok, non-blocking connect + select + SO_ERROR clean\n");
    }
    sock_close(fd);
}

/* Discriminating probe for the libcurl connect wait. It
   repeats the wait in the exact shape Curl_socket_check uses
   for a writability check -- the socket registered in both
   the write set and the error set, because POLLPRI is part of
   the events that check asks for -- against connects whose
   outcome is fixed in advance: two that succeed (a private
   listener with its own acceptor thread, so no other check's
   connection budget is involved) and one that is refused (a
   port with no listener). Each case prints the select return
   value, both FD_ISSET results, both fd_counts as select
   left them, and SO_ERROR, which together separate "the
   wait reported a completed connect as an error" from "the
   connect really failed". Diagnostic only: it prints its
   observations and never fails the battery. */
static sock_t probe_listen_fd;

static void *probe_acceptor(void *arg) {
    (void)arg;
    for (int i = 0; i < 2; i++) {
        sock_t fd = accept(probe_listen_fd, NULL, NULL);
        if (!sock_valid(fd)) return NULL;
        /* Hold the accepted side briefly so the client's wait
           observes a fully established connection, then drop
           it; the client never sends data. */
        sleep_ms(250);
        sock_close(fd);
    }
    return NULL;
}

static void probe_wait_case(int port, int with_except, const char *name) {
    sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (!sock_valid(fd)) {
        printf("curlwait %s: socket failed\n", name);
        return;
    }
#ifdef _WIN32
    u_long nb = 1;
    if (ioctlsocket(fd, FIONBIO, &nb) != 0) {
        printf("curlwait %s: ioctlsocket failed, WSA error %d\n",
               name, WSAGetLastError());
        sock_close(fd);
        return;
    }
#else
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) != 0) {
        printf("curlwait %s: fcntl O_NONBLOCK failed, errno %d (%s)\n",
               name, errno, strerror(errno));
        sock_close(fd);
        return;
    }
#endif
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((unsigned short)port);
    int rc = connect(fd, (struct sockaddr *)&a, sizeof(a));
    if (rc == 0) {
        printf("curlwait %s: connected immediately\n", name);
        sock_close(fd);
        return;
    }
#ifdef _WIN32
    if (WSAGetLastError() != WSAEWOULDBLOCK) {
        printf("curlwait %s: connect failed at once, WSA error %d\n",
               name, WSAGetLastError());
        sock_close(fd);
        return;
    }
#else
    if (errno != EINPROGRESS) {
        printf("curlwait %s: connect failed at once, errno %d (%s)\n",
               name, errno, strerror(errno));
        sock_close(fd);
        return;
    }
#endif
    fd_set wfds, efds;
    FD_ZERO(&wfds);
    FD_ZERO(&efds);
    FD_SET(fd, &wfds);
    if (with_except) FD_SET(fd, &efds);
    struct timeval tv = { 3, 0 };
#ifdef _WIN32
    printf("curlwait %s: pre-select fd_count write=%u except=%u, "
           "t=%llu ms\n", name, wfds.fd_count,
           with_except ? efds.fd_count : 0u, now_ms());
    fflush(stdout);
#endif
    rc = select((int)fd + 1, NULL, &wfds, with_except ? &efds : NULL, &tv);
#ifdef _WIN32
    printf("curlwait %s: select rc=%d, WSA error %d, FD_ISSET write=%d "
           "except=%d, post fd_count write=%u except=%u, t=%llu ms\n",
           name, rc, rc < 0 ? WSAGetLastError() : 0,
           FD_ISSET(fd, &wfds) != 0,
           with_except ? FD_ISSET(fd, &efds) != 0 : -1,
           wfds.fd_count, with_except ? efds.fd_count : 0u, now_ms());
#else
    printf("curlwait %s: select rc=%d, FD_ISSET write=%d except=%d, "
           "t=%llu ms\n", name, rc, FD_ISSET(fd, &wfds) != 0,
           with_except ? FD_ISSET(fd, &efds) != 0 : -1, now_ms());
#endif
    fflush(stdout);
    {
        int soerr = 0;
#ifdef _WIN32
        int olen = sizeof(soerr);
#else
        socklen_t olen = sizeof(soerr);
#endif
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&soerr,
                       &olen) == 0)
            printf("curlwait %s: SO_ERROR=%d\n", name, soerr);
        else
            printf("curlwait %s: getsockopt SO_ERROR failed\n", name);
        fflush(stdout);
    }
    sock_close(fd);
}

static void probe_curl_wait(void) {
    probe_listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (!sock_valid(probe_listen_fd)) {
        printf("curlwait: listener socket failed\n");
        return;
    }
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = 0;
    if (bind(probe_listen_fd, (struct sockaddr *)&a, sizeof(a)) ||
        listen(probe_listen_fd, 4)) {
        printf("curlwait: listener bind/listen failed\n");
        sock_close(probe_listen_fd);
        return;
    }
#ifdef _WIN32
    int alen = sizeof(a);
#else
    socklen_t alen = sizeof(a);
#endif
    if (getsockname(probe_listen_fd, (struct sockaddr *)&a, &alen)) {
        printf("curlwait: getsockname failed\n");
        sock_close(probe_listen_fd);
        return;
    }
    int port = ntohs(a.sin_port);
    thread_t th_acc;
    if (thread_create(&th_acc, probe_acceptor)) {
        printf("curlwait: acceptor thread failed\n");
        sock_close(probe_listen_fd);
        return;
    }
    printf("curlwait: private listener on 127.0.0.1:%d, t=%llu ms\n",
           port, now_ms());
    fflush(stdout);
    probe_wait_case(port, 0, "success-write-only");
    probe_wait_case(port, 1, "success-write-except");
    thread_join(th_acc);
    sock_close(probe_listen_fd);
    /* Refused case: a port that was bound a moment ago and is
       now closed, waited on in the same write+except shape. */
    {
        sock_t t = socket(AF_INET, SOCK_STREAM, 0);
        int dead = 0;
        if (sock_valid(t)) {
            memset(&a, 0, sizeof(a));
            a.sin_family = AF_INET;
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            a.sin_port = 0;
            if (bind(t, (struct sockaddr *)&a, sizeof(a)) == 0) {
#ifdef _WIN32
                int tl = sizeof(a);
#else
                socklen_t tl = sizeof(a);
#endif
                if (getsockname(t, (struct sockaddr *)&a, &tl) == 0)
                    dead = ntohs(a.sin_port);
            }
            sock_close(t);
        }
        if (dead) probe_wait_case(dead, 1, "refused-write-except");
        else printf("curlwait refused-write-except: no dead port\n");
    }
#ifdef _WIN32
    /* Contrast on a third successful connect: WSAPoll with the
       events a writability check asks for (POLLOUT|POLLPRI). */
    probe_listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (sock_valid(probe_listen_fd)) {
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = 0;
        if (bind(probe_listen_fd, (struct sockaddr *)&a, sizeof(a)) == 0 &&
            listen(probe_listen_fd, 4) == 0) {
            int alen2 = sizeof(a);
            if (getsockname(probe_listen_fd, (struct sockaddr *)&a,
                            &alen2) == 0) {
                int port2 = ntohs(a.sin_port);
                /* Three fresh connects, one per event mask, to
                   isolate which requested bit a WSAPoll failure
                   belongs to: POLLOUT alone (the shape the nb
                   probe used successfully on a refused connect),
                   POLLPRI alone, and the POLLOUT|POLLPRI pair a
                   writability check in Curl_socket_check form
                   asks for. */
                static const struct { short events; const char *name; }
                masks[3] = {
                    { POLLOUT, "pollout" },
                    { POLLPRI, "pollpri" },
                    { POLLOUT | POLLPRI, "pollout+pollpri" },
                };
                for (int mi = 0; mi < 3; mi++) {
                    sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
                    if (!sock_valid(fd)) continue;
                    u_long nb = 1;
                    ioctlsocket(fd, FIONBIO, &nb);
                    struct sockaddr_in d;
                    memset(&d, 0, sizeof(d));
                    d.sin_family = AF_INET;
                    d.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                    d.sin_port = htons((unsigned short)port2);
                    int crc = connect(fd, (struct sockaddr *)&d, sizeof(d));
                    if (crc != 0 && WSAGetLastError() == WSAEWOULDBLOCK) {
                        WSAPOLLFD pfd;
                        pfd.fd = fd;
                        pfd.events = masks[mi].events;
                        pfd.revents = 0;
                        int prc = WSAPoll(&pfd, 1, 3000);
                        printf("curlwait success-wsapoll-%s: rc=%d "
                               "revents=0x%x, WSA error %d, t=%llu ms\n",
                               masks[mi].name, prc,
                               (unsigned)pfd.revents,
                               prc < 0 ? WSAGetLastError() : 0, now_ms());
                        fflush(stdout);
                    } else {
                        printf("curlwait success-wsapoll-%s: "
                               "connect rc=%d\n", masks[mi].name, crc);
                    }
                    sock_close(fd);
                }
                /* Drain the pending connections so the listener
                   closes cleanly. */
                for (int di = 0; di < 3; di++) {
                    sock_t afd = accept(probe_listen_fd, NULL, NULL);
                    if (sock_valid(afd)) sock_close(afd);
                }
            }
        }
        sock_close(probe_listen_fd);
    }
#endif
}

/* ---------------- round-10 probes: libcurl internals ---------
   The round-9 probes established that the raw wait primitives
   behave correctly in the exact shapes Curl_socket_check uses,
   on sockets the battery creates itself. What they cannot see
   is the socket libcurl creates and the wait libcurl actually
   performs on Windows: in the multi interface that wait is not
   select() but the WSAEventSelect + WSAWaitForMultipleEvents
   path in multi_wait, and the easy loop polls with a 1000 ms
   cap (lib/easy.c easy_transfer) -- which is where the failure
   message's "after 1000 ms" comes from. The three probes below
   observe that layer: one replays multi_wait's Winsock sequence
   verbatim on a raw socket, one runs an easy transfer with the
   connection-filter traces enabled, and one drives the multi
   interface the way easy_transfer does while dumping the raw
   state of the very socket libcurl opened (captured through
   CURLOPT_OPENSOCKETFUNCTION) after every poll. */

/* A private HTTP responder for the trace/multi probes: the
   battery's own HTTP server has a two-connection budget that
   check_http and the raw probe already spend, so these probes
   serve themselves. */
static sock_t probe_srv_fd;
static void *probe_srv_acceptor(void *arg) {
    (void)arg;
    for (int i = 0; i < 4; i++) {
        sock_t fd = accept(probe_srv_fd, NULL, NULL);
        if (!sock_valid(fd)) return NULL;
        char req[1024];
        int n = (int)recv(fd, req, (int)sizeof(req) - 1, 0);
        (void)n;
        static const char resp[] =
            "HTTP/1.1 200 OK\r\nContent-Length: 13\r\n"
            "Connection: close\r\n\r\ntinyc-http-ok";
        send(fd, resp, (int)(sizeof(resp) - 1), 0);
        sleep_ms(50);
        sock_close(fd);
    }
    return NULL;
}

static int probe_srv_start(void) {
    probe_srv_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (!sock_valid(probe_srv_fd)) return 0;
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = 0;
    if (bind(probe_srv_fd, (struct sockaddr *)&a, sizeof(a)) ||
        listen(probe_srv_fd, 4)) {
        sock_close(probe_srv_fd);
        return 0;
    }
#ifdef _WIN32
    int alen = sizeof(a);
#else
    socklen_t alen = sizeof(a);
#endif
    if (getsockname(probe_srv_fd, (struct sockaddr *)&a, &alen)) {
        sock_close(probe_srv_fd);
        return 0;
    }
    thread_t th;
    if (thread_create(&th, probe_srv_acceptor)) {
        sock_close(probe_srv_fd);
        return 0;
    }
    /* The acceptor thread is not joined: it may still be
       blocked in accept() when the probe is done, and the
       process exits right after the probes in the failure
       path that runs them. */
    return ntohs(a.sin_port);
}

static void probe_srv_stop(void) {
    sock_close(probe_srv_fd);
}

/* Replay, call for call, the sequence multi_wait performs on
   Windows for a connecting socket whose pollset asks for
   writability (vendor-curl lib/multi.c): WSAEventSelect with
   FD_WRITE|FD_CONNECT|FD_CLOSE, the reset_socket_fdwrite
   getsockopt + zero-length send, a zero-timeout Curl_poll
   pre-check in Curl_socket_check's write+except shape, the
   WSAWaitForMultipleEvents wait, WSAEnumNetworkEvents, and
   disassociation -- then the writability check cf_tcp_connect
   performs next, in the same write+except shape. Every step
   prints its own result, so the step whose behaviour diverges
   from a plain connect names itself. */
static void probe_curl_dance(void) {
#ifdef _WIN32
    probe_listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (!sock_valid(probe_listen_fd)) {
        printf("curldance: listener socket failed\n");
        return;
    }
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = 0;
    if (bind(probe_listen_fd, (struct sockaddr *)&a, sizeof(a)) ||
        listen(probe_listen_fd, 4)) {
        printf("curldance: listener bind/listen failed\n");
        sock_close(probe_listen_fd);
        return;
    }
    int alen = sizeof(a);
    if (getsockname(probe_listen_fd, (struct sockaddr *)&a, &alen)) {
        printf("curldance: getsockname failed\n");
        sock_close(probe_listen_fd);
        return;
    }
    int port = ntohs(a.sin_port);
    thread_t th_acc;
    if (thread_create(&th_acc, probe_acceptor)) {
        printf("curldance: acceptor thread failed\n");
        sock_close(probe_listen_fd);
        return;
    }
    printf("curldance: private listener on 127.0.0.1:%d, t=%llu ms\n",
           port, now_ms());
    fflush(stdout);

    sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (!sock_valid(fd)) { printf("curldance: socket failed\n"); return; }
    u_long nb = 1;
    ioctlsocket(fd, FIONBIO, &nb);
    struct sockaddr_in d;
    memset(&d, 0, sizeof(d));
    d.sin_family = AF_INET;
    d.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    d.sin_port = htons((unsigned short)port);
    int crc = connect(fd, (struct sockaddr *)&d, sizeof(d));
    printf("curldance: connect rc=%d, WSA error %d, t=%llu ms\n",
           crc, crc != 0 ? WSAGetLastError() : 0, now_ms());
    fflush(stdout);
    if (crc == 0 || WSAGetLastError() != WSAEWOULDBLOCK) {
        sock_close(fd);
        sock_close(probe_listen_fd);
        return;
    }

    HANDLE ev = WSACreateEvent();
    printf("curldance: WSACreateEvent -> %s\n",
           ev == WSA_INVALID_EVENT ? "INVALID" : "ok");
    long mask = FD_WRITE | FD_CONNECT | FD_CLOSE;
    int src = WSAEventSelect(fd, ev, mask);
    printf("curldance: WSAEventSelect(mask=0x%lx) rc=%d, WSA error %d\n",
           mask, src, src != 0 ? WSAGetLastError() : 0);
    fflush(stdout);

    /* reset_socket_fdwrite: SO_TYPE query, then send(s, NULL, 0, 0)
       on stream sockets. */
    int stype = 0, slen = (int)sizeof(stype);
    int grc = getsockopt(fd, SOL_SOCKET, SO_TYPE, (char *)&stype, &slen);
    int sendrc = -999, senderr = 0;
    if (grc == 0 && stype == SOCK_STREAM) {
        sendrc = send(fd, NULL, 0, 0);
        senderr = sendrc < 0 ? WSAGetLastError() : 0;
    }
    printf("curldance: reset-fdwrite: getsockopt SO_TYPE rc=%d "
           "type=%d, send(NULL,0,0) rc=%d, WSA error %d\n",
           grc, stype, sendrc, senderr);
    fflush(stdout);

    /* The zero-timeout pre-check, in the write+except shape. */
    {
        fd_set wfds, efds;
        FD_ZERO(&wfds); FD_ZERO(&efds);
        FD_SET(fd, &wfds); FD_SET(fd, &efds);
        struct timeval tv = { 0, 0 };
        int prc = select((int)fd + 1, NULL, &wfds, &efds, &tv);
        printf("curldance: pre-check select(0) rc=%d write=%d "
               "except=%d, t=%llu ms\n", prc,
               FD_ISSET(fd, &wfds) != 0, FD_ISSET(fd, &efds) != 0,
               now_ms());
        fflush(stdout);
    }

    unsigned long long w0 = now_ms();
    DWORD wrc = WSAWaitForMultipleEvents(1, &ev, FALSE, 1000, FALSE);
    printf("curldance: WSAWaitForMultipleEvents rc=%lu "
           "(OBJECT_0=%lu TIMEOUT=%lu FAILED=%lu) after %llu ms, "
           "WSA error %d, t=%llu ms\n",
           (unsigned long)wrc, (unsigned long)WAIT_OBJECT_0,
           (unsigned long)WAIT_TIMEOUT, (unsigned long)WAIT_FAILED,
           now_ms() - w0,
           wrc == WAIT_FAILED ? WSAGetLastError() : 0, now_ms());
    fflush(stdout);

    WSANETWORKEVENTS ne;
    memset(&ne, 0, sizeof(ne));
    int erc = WSAEnumNetworkEvents(fd, NULL, &ne);
    printf("curldance: WSAEnumNetworkEvents rc=%d, "
           "lNetworkEvents=0x%lx, iErrorCode[CONNECT]=%d, "
           "iErrorCode[WRITE]=%d, WSA error %d\n",
           erc, ne.lNetworkEvents, ne.iErrorCode[FD_CONNECT_BIT],
           ne.iErrorCode[FD_WRITE_BIT],
           erc != 0 ? WSAGetLastError() : 0);
    fflush(stdout);

    int drc = WSAEventSelect(fd, ev, 0);
    printf("curldance: WSAEventSelect(disassociate) rc=%d\n", drc);

    /* cf_tcp_connect's next step: SOCKET_WRITABLE(sock, 0), the
       Curl_socket_check write+except shape at zero timeout --
       then once more with a short timeout, to separate "not
       ready at this instant" from "reported in error". */
    for (int attempt = 0; attempt < 2; attempt++) {
        fd_set wfds, efds;
        FD_ZERO(&wfds); FD_ZERO(&efds);
        FD_SET(fd, &wfds); FD_SET(fd, &efds);
        struct timeval tv = { 0, attempt ? 200000 : 0 };
        int src2 = select((int)fd + 1, NULL, &wfds, &efds, &tv);
        int soerr = 0, olen = sizeof(soerr);
        getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&soerr, &olen);
        printf("curldance: post-dance select(%s) rc=%d write=%d "
               "except=%d SO_ERROR=%d, t=%llu ms\n",
               attempt ? "200ms" : "0", src2,
               FD_ISSET(fd, &wfds) != 0, FD_ISSET(fd, &efds) != 0,
               soerr, now_ms());
        fflush(stdout);
    }
    WSACloseEvent(ev);
    sock_close(fd);
    sock_close(probe_listen_fd);
#else
    printf("curldance: Windows-only probe, skipped\n");
#endif
}

/* An easy transfer against the private responder with the
   connection-filter traces enabled: the trace lines name each
   cf_tcp_connect evaluation and its outcome ("not connected
   yet", "connected", the baller's connect -> result lines),
   interleaved with this file's timestamps via the debug
   callback check_http already installs. */
static void probe_curl_trace(void) {
    int port = probe_srv_start();
    if (!port) { printf("curltrace: private listener failed\n"); return; }
    CURLcode grc = curl_global_trace("all");
    printf("curltrace: curl_global_trace(all) -> %d, t=%llu ms\n",
           (int)grc, now_ms());
    fflush(stdout);
    char url[64];
    char errbuf[CURL_ERROR_SIZE];
    CURL *c = curl_easy_init();
    if (!c) { printf("curltrace: init failed\n"); probe_srv_stop(); return; }
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, wr);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(c, CURLOPT_DEBUGFUNCTION, curl_debug_cb);
    curl_easy_setopt(c, CURLOPT_VERBOSE, 1L);
    errbuf[0] = 0;
    clen = 0; cbuf[0] = 0;
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/hello", port);
    curl_easy_setopt(c, CURLOPT_URL, url);
    unsigned long long t0 = now_ms();
    CURLcode rc = curl_easy_perform(c);
    printf("curltrace: perform rc=%d after %llu ms, body match=%d%s%s\n",
           (int)rc, now_ms() - t0,
           strstr(cbuf, "tinyc-http-ok") != NULL,
           errbuf[0] ? ": " : "", errbuf);
    fflush(stdout);
    curl_easy_cleanup(c);
    probe_srv_stop();
}

/* Drive the multi interface exactly the way easy_transfer does
   (poll with a 1000 ms cap, then perform), capturing the socket
   libcurl opens through CURLOPT_OPENSOCKETFUNCTION and dumping
   that socket's raw state after every poll: if libcurl declares
   the connect failed while the raw state of its own socket says
   writable/no-error, the misread is inside libcurl; if the raw
   state says except/no-write, the socket really is in that
   state after multi_wait's Winsock sequence. */
static sock_t multi_probe_fd;
static curl_socket_t multi_opensocket(void *clientp, curlsocktype purpose,
                                      struct curl_sockaddr *address) {
    (void)clientp; (void)purpose;
    curl_socket_t s = socket(address->family, address->socktype,
                             address->protocol);
    multi_probe_fd = s;
    fprintf(stderr, "curlmulti: opensocket fd=%lld, t=%llu ms\n",
            (long long)s, now_ms());
    return s;
}

static void multi_dump_fd_state(int attempt, int iter) {
    if (!sock_valid(multi_probe_fd)) return;
    /* Once the transfer finishes, libcurl closes the socket;
       state read from a closed handle is meaningless, so say
       that instead of printing whatever the stale sets hold. */
    {
        int stype = 0;
#ifdef _WIN32
        int slen = (int)sizeof(stype);
#else
        socklen_t slen = sizeof(stype);
#endif
        if (getsockopt(multi_probe_fd, SOL_SOCKET, SO_TYPE,
                       (char *)&stype, &slen) != 0) {
            printf("curlmulti attempt %d iter %d: raw fd state: "
                   "fd no longer a live socket (closed), t=%llu ms\n",
                   attempt, iter, now_ms());
            fflush(stdout);
            return;
        }
    }
    fd_set wfds, efds;
    FD_ZERO(&wfds); FD_ZERO(&efds);
    FD_SET(multi_probe_fd, &wfds); FD_SET(multi_probe_fd, &efds);
    struct timeval tv = { 0, 0 };
    int rc = select((int)multi_probe_fd + 1, NULL, &wfds, &efds, &tv);
    int soerr = 0;
#ifdef _WIN32
    int olen = sizeof(soerr);
#else
    socklen_t olen = sizeof(soerr);
#endif
    int grc = getsockopt(multi_probe_fd, SOL_SOCKET, SO_ERROR,
                         (char *)&soerr, &olen);
    printf("curlmulti attempt %d iter %d: raw fd state: select(0) "
           "rc=%d write=%d except=%d, SO_ERROR=%d (getsockopt rc=%d), "
           "t=%llu ms\n", attempt, iter, rc,
           FD_ISSET(multi_probe_fd, &wfds) != 0,
           FD_ISSET(multi_probe_fd, &efds) != 0,
           grc == 0 ? soerr : -1, grc, now_ms());
    fflush(stdout);
}

static void probe_curl_multi(void) {
    int port = probe_srv_start();
    if (!port) { printf("curlmulti: private listener failed\n"); return; }
    for (int attempt = 1; attempt <= 2; attempt++) {
        multi_probe_fd = (sock_t)-1;
        CURL *c = curl_easy_init();
        CURLM *m = curl_multi_init();
        if (!c || !m) { printf("curlmulti: init failed\n"); break; }
        char url[64];
        snprintf(url, sizeof(url), "http://127.0.0.1:%d/hello", port);
        curl_easy_setopt(c, CURLOPT_URL, url);
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, wr);
        curl_easy_setopt(c, CURLOPT_OPENSOCKETFUNCTION, multi_opensocket);
        clen = 0; cbuf[0] = 0;
        curl_multi_add_handle(m, c);
        unsigned long long t0 = now_ms();
        int done = 0;
        for (int iter = 0; iter < 30 && !done; iter++) {
            int pollrc = -1;
            unsigned long long p0 = now_ms();
            CURLMcode pmc = curl_multi_poll(m, NULL, 0, 1000, &pollrc);
            unsigned long long p1 = now_ms();
            int running = 0;
            CURLMcode mc = curl_multi_perform(m, &running);
            printf("curlmulti attempt %d iter %d: poll %llu ms "
                   "(mc=%d pollrc=%d), perform mc=%d running=%d, "
                   "elapsed %llu ms\n", attempt, iter, p1 - p0,
                   (int)pmc, pollrc, (int)mc, running, p1 - t0);
            fflush(stdout);
            multi_dump_fd_state(attempt, iter);
            int queued = 0;
            CURLMsg *msg = curl_multi_info_read(m, &queued);
            if (msg) {
                printf("curlmulti attempt %d: info_read result=%d "
                       "(%s) after %llu ms, body match=%d\n",
                       attempt, (int)msg->data.result,
                       curl_easy_strerror(msg->data.result),
                       now_ms() - t0,
                       strstr(cbuf, "tinyc-http-ok") != NULL);
                fflush(stdout);
                done = 1;
            } else if (!running) {
                printf("curlmulti attempt %d: no running handles, "
                       "no message, elapsed %llu ms\n",
                       attempt, now_ms() - t0);
                fflush(stdout);
                done = 1;
            }
        }
#ifdef _WIN32
        if (sock_valid(multi_probe_fd)) {
            WSANETWORKEVENTS ne;
            memset(&ne, 0, sizeof(ne));
            int erc = WSAEnumNetworkEvents(multi_probe_fd, NULL, &ne);
            printf("curlmulti attempt %d: final WSAEnumNetworkEvents "
                   "rc=%d, lNetworkEvents=0x%lx, WSA error %d\n",
                   attempt, erc, ne.lNetworkEvents,
                   erc != 0 ? WSAGetLastError() : 0);
            fflush(stdout);
        }
#endif
        curl_multi_remove_handle(m, c);
        curl_easy_cleanup(c);
        curl_multi_cleanup(m);
    }
    probe_srv_stop();
}

/* The ws/wss handlers are referenced only from the static
   protocols table in url.c, so a link that pulls archive
   members only on direct reference drops them and the ws
   scheme is reported unsupported even though libcurl.a
   contains them (seen on the mac-host link). Reference them
   directly so the archive pull sees them on every platform;
   the linker resolves the names, the object types do not
   matter here. */
extern const char Curl_handler_ws[];
extern const char Curl_handler_wss[];
static const void *tinyc_ws_handler_refs[] = {
    (const void *)Curl_handler_ws,
    (const void *)Curl_handler_wss,
};

/* Probe whether the ws scheme is recognised at all, before any
   server is involved: a closed port must fail with "couldn't
   connect" (7); "unsupported protocol" (1) means the protocol
   table lost the ws handler, which is a different defect from
   any network failure. */
static int check_ws_scheme(void) {
    CURL *c = curl_easy_init();
    if (!c) { printf("curl: init failed\n"); return 1; }
    curl_easy_setopt(c, CURLOPT_URL, "ws://127.0.0.1:1/");
    curl_easy_setopt(c, CURLOPT_CONNECT_ONLY, 2L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 2000L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 5000L);
    CURLcode rc = curl_easy_perform(c);
    curl_easy_cleanup(c);
    if (rc == CURLE_UNSUPPORTED_PROTOCOL) {
        printf("curl: ws scheme NOT supported (protocol table)\n");
        return 1;
    }
    printf("curl: ws scheme recognised (probe rc=%d)\n", (int)rc);
    return 0;
}

int main(int argc, char **argv) {
    /* Unbuffered stdout: this process's result lines are the
       battery's evidence, and when the process has to be killed
       (the macOS hang) a block-buffered stdout takes every line
       since the last flush with it -- the run that hung lost
       even the "http GET and POST ok" line of a check that had
       passed. The server threads already report on stderr. */
    setvbuf(stdout, NULL, _IONBF, 0);
    base_port = argc > 1 ? atoi(argv[1]) : 18231;
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa)) { printf("WSAStartup failed\n"); return 1; }
#endif
    (void)tinyc_ws_handler_refs;
    if (check_ws_scheme()) return 1;
    /* The CA the HTTPS check verifies against, as a file for
       CURLOPT_CAINFO. */
    const char *cafile = "default_libs_ca.pem";
    FILE *cf = fopen(cafile, "wb");
    if (!cf) { perror("cafile"); return 1; }
    fwrite(TEST_CA_PEM, 1, strlen(TEST_CA_PEM), cf);
    fclose(cf);

    thread_t th_http, th_ws;
    thread_create(&th_http, http_server);
    thread_create(&th_ws, ws_server);
    if (!wait_ready(&ready_http, "http", base_port)) return 1;
    if (check_http()) { probe_raw_connect(); probe_nb_connect(); probe_curl_wait(); probe_curl_dance(); probe_curl_trace(); probe_curl_multi(); return 1; }
    if (!wait_ready(&ready_ws, "ws", base_port + 2)) return 1;
    if (check_ws()) return 1;
    thread_join(th_http);
    thread_join(th_ws);

    /* The HTTPS check connects twice (verified, then no-CA);
       the server thread serves both sequentially. */
    thread_t th_tls;
#ifndef _WIN32
    /* Watchdog for the TLS phase (see the block comment above
       https_server): 75 s covers the client timeout (60 s) and
       the server bounds (45 s), so it only fires when a single
       call itself never returns. */
    signal(SIGALRM, tls_watchdog);
    alarm(75);
#endif
    thread_create(&th_tls, https_server);
    if (!wait_ready(&ready_tls, "tls", base_port + 1)) return 1;
    if (check_https(cafile)) return 1;
    thread_join(th_tls);
#ifndef _WIN32
    alarm(0);
#endif
    remove(cafile);
    printf("default libs battery 2 ok\n");
    return 0;
}
