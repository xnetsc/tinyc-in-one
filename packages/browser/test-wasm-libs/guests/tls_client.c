/* mbedTLS as a TLS client against a local OpenSSL server
 * (openssl s_server -echo behind the suite's WebSocket-to-TCP
 * bridge; the handshake runs end to end between this guest
 * and OpenSSL). The CA is staged into the guest filesystem
 * and loaded with mbedtls_x509_crt_parse_file, verification
 * is required, and the second leg repeats the handshake
 * against an unrelated CA, which must fail with the x509
 * verification error. Linked with the native spellings:
 * -lmbedtls -lmbedx509 -lmbedcrypto. */
#include <stdio.h>
#include <string.h>
#include "guest_check.h"
#include <mbedtls/ssl.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/error.h>
#include "tls_test_data.h"

#ifndef TLS_BRIDGE_PORT
#define TLS_BRIDGE_PORT 0
#endif

static int write_file(const char *path, const char *text) {
  FILE *f = fopen(path, "wb");
  if (!f) return -1;
  fwrite(text, 1, strlen(text), f);
  fclose(f);
  return 0;
}

static int run_leg(const char *ca_path, int *verify_flags_out,
                   char *version_out, char *suite_out) {
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca;
  mbedtls_net_context net;
  char port[8];
  int ret;

  mbedtls_entropy_init(&entropy);
  mbedtls_ctr_drbg_init(&drbg);
  mbedtls_ssl_init(&ssl);
  mbedtls_ssl_config_init(&conf);
  mbedtls_x509_crt_init(&ca);
  mbedtls_net_init(&net);

  ret = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                              (const unsigned char *) "tinyc-tls-client",
                              strlen("tinyc-tls-client"));
  if (ret != 0) goto out;
  ret = mbedtls_x509_crt_parse_file(&ca, ca_path);
  if (ret != 0) goto out;
  ret = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT);
  if (ret != 0) goto out;
  mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
  mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&conf, &ca, NULL);
  ret = mbedtls_ssl_setup(&ssl, &conf);
  if (ret != 0) goto out;
  ret = mbedtls_ssl_set_hostname(&ssl, "127.0.0.1");
  if (ret != 0) goto out;
  snprintf(port, sizeof(port), "%d", TLS_BRIDGE_PORT);
  ret = mbedtls_net_connect(&net, "127.0.0.1", port, MBEDTLS_NET_PROTO_TCP);
  if (ret != 0) goto out;
  mbedtls_ssl_set_bio(&ssl, &net, mbedtls_net_send, mbedtls_net_recv, NULL);
  ret = mbedtls_ssl_handshake(&ssl);
  if (ret != 0) goto out;
  *verify_flags_out = (int) mbedtls_ssl_get_verify_result(&ssl);
  if (version_out) {
    strcpy(version_out, mbedtls_ssl_get_version(&ssl));
    strcpy(suite_out, mbedtls_ssl_get_ciphersuite(&ssl));
  }
  {
    static const char msg[] = "ping-tls-88";
    unsigned char buf[64];
    int n;
    size_t off = 0;
    while (off < sizeof(msg) - 1) {
      n = mbedtls_ssl_write(&ssl, (const unsigned char *) msg + off,
                            sizeof(msg) - 1 - off);
      if (n < 0) { ret = n; goto out; }
      off += (size_t) n;
    }
    memset(buf, 0, sizeof(buf));
    n = mbedtls_ssl_read(&ssl, buf, sizeof(buf) - 1);
    if (n < 0) { ret = n; goto out; }
    if (n != (int) (sizeof(msg) - 1) || memcmp(buf, msg, sizeof(msg) - 1) != 0) {
      ret = -1000;
      goto out;
    }
  }
  mbedtls_ssl_close_notify(&ssl);
  ret = 0;
out:
  mbedtls_net_free(&net);
  mbedtls_x509_crt_free(&ca);
  mbedtls_ssl_free(&ssl);
  mbedtls_ssl_config_free(&conf);
  mbedtls_ctr_drbg_free(&drbg);
  mbedtls_entropy_free(&entropy);
  return ret;
}

int main(void) {
  int flags = -1;
  char version[32] = "";
  char suite[64] = "";
  int ret;

  CK("stage_ca", write_file("/ca.pem", TLS_CA_PEM) == 0);
  CK("stage_wrong_ca", write_file("/wrong-ca.pem", TLS_WRONG_CA_PEM) == 0);

  ret = run_leg("/ca.pem", &flags, version, suite);
  CK("openssl_handshake", ret == 0);
  CK("openssl_verify_clean", flags == 0);
  if (ret == 0) printf("ok tls-negotiated (%s, %s)\n", version, suite);

  flags = -1;
  ret = run_leg("/wrong-ca.pem", &flags, NULL, NULL);
  CK("wrong_ca_rejected", ret == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED);

  DONE();
}
