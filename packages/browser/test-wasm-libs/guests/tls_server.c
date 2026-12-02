/* mbedTLS as a TLS server, in process: a server thread and
 * this main thread run a mutually authenticated handshake
 * over a host-transport socket pair (the platform has no
 * listening socket, so the net module's accept path cannot
 * be exercised; the server protocol machine is the same one
 * a net-accepted connection would drive). Certificates and
 * keys are staged into the guest filesystem and loaded
 * through the file APIs; the CA directory form
 * (mbedtls_x509_crt_parse_path) and mbedtls_net_usleep are
 * exercised on the way. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include "guest_check.h"
#include <mbedtls/ssl.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/pk.h>
#include "tls_test_data.h"

/* The host transport shim's pair face (the guest socket
 * headers are types-only; this is the channel the bundled
 * libraries' transports are built on). */
int tinyc_xport_socketpair(int domain, int type, int protocol, int sv[2]);
long tinyc_xport_send(int fd, const void *buf, size_t len, int flags);
long tinyc_xport_recv(int fd, void *buf, size_t len, int flags);
int tinyc_xport_poll(struct pollfd *fds, unsigned long nfds, int timeout);
int tinyc_xport_close(int fd);

static int write_file(const char *path, const char *text) {
  FILE *f = fopen(path, "wb");
  if (!f) return -1;
  fwrite(text, 1, strlen(text), f);
  fclose(f);
  return 0;
}

/* The transport face reports failure as -1 with the reason
 * in errno (the BSD shape); a would-block is -1/EAGAIN. The
 * waits below poll in bounded slices and yield between them:
 * on the cooperative thread tier a single unbounded host
 * wait parks the thread's stack inside one shim call, which
 * the scheduler cannot interleave with the peer thread. */
static int bio_send(void *ctx, const unsigned char *buf, size_t len) {
  int fd = *(int *) ctx;
  size_t off = 0;
  while (off < len) {
    long n = tinyc_xport_send(fd, buf + off, len - off, 0);
    if (n < 0 && errno == EAGAIN) {
      struct pollfd pfd;
      int pr;
      pfd.fd = fd;
      pfd.events = POLLOUT;
      pfd.revents = 0;
      pr = tinyc_xport_poll(&pfd, 1, 25);
      if (pr < 0) return MBEDTLS_ERR_NET_SEND_FAILED;
      if (pr == 0) sched_yield();
      continue;
    }
    if (n <= 0) return MBEDTLS_ERR_NET_SEND_FAILED;
    off += (size_t) n;
  }
  return (int) len;
}

static int bio_recv(void *ctx, unsigned char *buf, size_t len) {
  int fd = *(int *) ctx;
  for (;;) {
    long n = tinyc_xport_recv(fd, buf, len, 0);
    if (n < 0 && errno == EAGAIN) {
      struct pollfd pfd;
      int pr;
      pfd.fd = fd;
      pfd.events = POLLIN;
      pfd.revents = 0;
      pr = tinyc_xport_poll(&pfd, 1, 25);
      if (pr < 0) return MBEDTLS_ERR_NET_RECV_FAILED;
      if (pr == 0) sched_yield();
      continue;
    }
    if (n < 0) return MBEDTLS_ERR_NET_RECV_FAILED;
    return (int) n;
  }
}

struct side_result {
  int fd;
  int handshake_ret;
  int verify_flags;
  int io_ret;
};

static void *server_main(void *arg) {
  struct side_result *res = (struct side_result *) arg;
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca, own;
  mbedtls_pk_context key;
  int ret;

  res->handshake_ret = -1;
  res->verify_flags = -1;
  res->io_ret = -1;
  mbedtls_entropy_init(&entropy);
  mbedtls_ctr_drbg_init(&drbg);
  mbedtls_ssl_init(&ssl);
  mbedtls_ssl_config_init(&conf);
  mbedtls_x509_crt_init(&ca);
  mbedtls_x509_crt_init(&own);
  mbedtls_pk_init(&key);

  ret = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                              (const unsigned char *) "tinyc-tls-server",
                              strlen("tinyc-tls-server"));
  if (ret != 0) goto out;
  if ((ret = mbedtls_x509_crt_parse_file(&ca, "/ca.pem")) != 0) goto out;
  if ((ret = mbedtls_x509_crt_parse_file(&own, "/server.crt")) != 0) goto out;
  if ((ret = mbedtls_pk_parse_keyfile(&key, "/server.key", NULL,
                                      mbedtls_ctr_drbg_random, &drbg)) != 0) goto out;
  if ((ret = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_SERVER,
                                         MBEDTLS_SSL_TRANSPORT_STREAM,
                                         MBEDTLS_SSL_PRESET_DEFAULT)) != 0) goto out;
  mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
  mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&conf, &ca, NULL);
  if ((ret = mbedtls_ssl_conf_own_cert(&conf, &own, &key)) != 0) goto out;
  if ((ret = mbedtls_ssl_setup(&ssl, &conf)) != 0) goto out;
  mbedtls_ssl_set_bio(&ssl, &res->fd, bio_send, bio_recv, NULL);
  ret = mbedtls_ssl_handshake(&ssl);
  res->handshake_ret = ret;
  if (ret != 0) goto out;
  res->verify_flags = (int) mbedtls_ssl_get_verify_result(&ssl);
  {
    unsigned char buf[64];
    int n = mbedtls_ssl_read(&ssl, buf, sizeof(buf) - 1);
    if (n != 16 || memcmp(buf, "hello-mutual-tls", 16) != 0) {
      res->io_ret = -2000;
      goto out;
    }
    n = mbedtls_ssl_write(&ssl, (const unsigned char *) "reply-mutual-tls", 16);
    if (n != 16) { res->io_ret = -2001; goto out; }
    res->io_ret = 0;
  }
  mbedtls_ssl_close_notify(&ssl);
out:
  mbedtls_pk_free(&key);
  mbedtls_x509_crt_free(&own);
  mbedtls_x509_crt_free(&ca);
  mbedtls_ssl_free(&ssl);
  mbedtls_ssl_config_free(&conf);
  mbedtls_ctr_drbg_free(&drbg);
  mbedtls_entropy_free(&entropy);
  return NULL;
}

int main(void) {
  int sv[2];
  pthread_t th;
  struct side_result sres;
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca, own;
  mbedtls_pk_context key;
  int ret;

  CK("stage_ca", write_file("/ca.pem", TLS_CA_PEM) == 0);
  CK("stage_server_crt", write_file("/server.crt", TLS_SERVER_CERT_PEM) == 0);
  CK("stage_server_key", write_file("/server.key", TLS_SERVER_KEY_PEM) == 0);
  CK("stage_client_crt", write_file("/client.crt", TLS_CLIENT_CERT_PEM) == 0);
  CK("stage_client_key", write_file("/client.key", TLS_CLIENT_KEY_PEM) == 0);
  CK("stage_ca_dir", write_file("/ca-dir/ca.pem", TLS_CA_PEM) == 0);

  /* The CA loaded from a directory of certificates. */
  {
    mbedtls_x509_crt dirchain;
    mbedtls_x509_crt_init(&dirchain);
    ret = mbedtls_x509_crt_parse_path(&dirchain, "/ca-dir");
    CK("parse_path", ret == 0 && dirchain.version != 0);
    mbedtls_x509_crt_free(&dirchain);
  }

  /* mbedtls_net_usleep runs on the host monotonic clock. */
  {
    struct timespec a, b;
    timespec_get(&a, TIME_UTC);
    mbedtls_net_usleep(30000);
    timespec_get(&b, TIME_UTC);
    long ms = (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000;
    CK("net_usleep", ms >= 15);
  }

  CK("socketpair", tinyc_xport_socketpair(1, 1, 0, sv) == 0);
  sres.fd = sv[1];
  CK("server_thread", pthread_create(&th, NULL, server_main, &sres) == 0);

  mbedtls_entropy_init(&entropy);
  mbedtls_ctr_drbg_init(&drbg);
  mbedtls_ssl_init(&ssl);
  mbedtls_ssl_config_init(&conf);
  mbedtls_x509_crt_init(&ca);
  mbedtls_x509_crt_init(&own);
  mbedtls_pk_init(&key);

  ret = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                              (const unsigned char *) "tinyc-tls-client2",
                              strlen("tinyc-tls-client2"));
  CK("client_seed", ret == 0);
  CK("client_ca", mbedtls_x509_crt_parse_file(&ca, "/ca.pem") == 0);
  CK("client_own", mbedtls_x509_crt_parse_file(&own, "/client.crt") == 0 &&
     mbedtls_pk_parse_keyfile(&key, "/client.key", NULL,
                              mbedtls_ctr_drbg_random, &drbg) == 0);
  CK("client_defaults",
     mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                 MBEDTLS_SSL_TRANSPORT_STREAM,
                                 MBEDTLS_SSL_PRESET_DEFAULT) == 0);
  mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
  mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&conf, &ca, NULL);
  CK("client_own_cert", mbedtls_ssl_conf_own_cert(&conf, &own, &key) == 0);
  CK("client_setup", mbedtls_ssl_setup(&ssl, &conf) == 0);
  CK("client_hostname", mbedtls_ssl_set_hostname(&ssl, "127.0.0.1") == 0);
  mbedtls_ssl_set_bio(&ssl, &sv[0], bio_send, bio_recv, NULL);
  ret = mbedtls_ssl_handshake(&ssl);
  CK("mutual_handshake", ret == 0);
  CK("client_verify_clean", (int) mbedtls_ssl_get_verify_result(&ssl) == 0);
  {
    int n = mbedtls_ssl_write(&ssl, (const unsigned char *) "hello-mutual-tls", 16);
    CK("client_write", n == 16);
    unsigned char buf[64];
    n = mbedtls_ssl_read(&ssl, buf, sizeof(buf) - 1);
    CK("client_read", n == 16 && memcmp(buf, "reply-mutual-tls", 16) == 0);
  }
  mbedtls_ssl_close_notify(&ssl);

  pthread_join(th, NULL);
  CK("server_handshake", sres.handshake_ret == 0);
  CK("server_verify_clean", sres.verify_flags == 0);
  CK("server_io", sres.io_ret == 0);

  mbedtls_pk_free(&key);
  mbedtls_x509_crt_free(&own);
  mbedtls_x509_crt_free(&ca);
  mbedtls_ssl_free(&ssl);
  mbedtls_ssl_config_free(&conf);
  mbedtls_ctr_drbg_free(&drbg);
  mbedtls_entropy_free(&entropy);
  tinyc_xport_close(sv[0]);
  tinyc_xport_close(sv[1]);

  DONE();
}
