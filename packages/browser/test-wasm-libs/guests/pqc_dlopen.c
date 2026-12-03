/* Post-quantum library (libpqc), dlopen form: no needed
 * entry — the guest loads libpqc by name and binds the PSA
 * entry points through dlsym. The key types and algorithm
 * identifiers are the PSA values from psa/crypto_values.h,
 * spelled here as the constants they are. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <dlfcn.h>
#include "guest_check.h"

#include <psa/crypto.h>

typedef psa_status_t (*init_fn)(void);
typedef psa_status_t (*import_fn)(const psa_key_attributes_t *,
                                  const uint8_t *, size_t,
                                  mbedtls_svc_key_id_t *);
typedef psa_status_t (*encap_fn)(mbedtls_svc_key_id_t, psa_algorithm_t,
                                 const psa_key_attributes_t *,
                                 mbedtls_svc_key_id_t *,
                                 uint8_t *, size_t, size_t *);
typedef psa_status_t (*decap_fn)(mbedtls_svc_key_id_t, psa_algorithm_t,
                                 const uint8_t *, size_t,
                                 const psa_key_attributes_t *,
                                 mbedtls_svc_key_id_t *);
typedef psa_status_t (*export_fn)(mbedtls_svc_key_id_t, uint8_t *, size_t,
                                  size_t *);
typedef psa_status_t (*sign_fn)(mbedtls_svc_key_id_t, psa_algorithm_t,
                                const uint8_t *, size_t,
                                uint8_t *, size_t, size_t *);
typedef psa_status_t (*verify_fn)(mbedtls_svc_key_id_t, psa_algorithm_t,
                                  const uint8_t *, size_t,
                                  const uint8_t *, size_t);
typedef psa_status_t (*destroy_fn)(mbedtls_svc_key_id_t);

int main(void) {
  void *h = dlopen("pqc", RTLD_NOW);
  CK("dlopen_pqc", h != NULL);
  if (!h) { printf("dlerror: %s\n", dlerror()); DONE(); }
  init_fn init = (init_fn)dlsym(h, "psa_crypto_init");
  import_fn import_key = (import_fn)dlsym(h, "psa_import_key");
  encap_fn encapsulate = (encap_fn)dlsym(h, "psa_encapsulate");
  decap_fn decapsulate = (decap_fn)dlsym(h, "psa_decapsulate");
  export_fn export_key = (export_fn)dlsym(h, "psa_export_key");
  sign_fn sign = (sign_fn)dlsym(h, "psa_sign_message");
  verify_fn verify = (verify_fn)dlsym(h, "psa_verify_message");
  destroy_fn destroy = (destroy_fn)dlsym(h, "psa_destroy_key");
  CK("dlsym_all", init && import_key && encapsulate && decapsulate &&
     export_key && sign && verify && destroy);
  CK("init", init() == PSA_SUCCESS);

  /* ML-KEM-512 round trip through the bound symbols. */
  {
    uint8_t seed[64];
    for (int i = 0; i < 64; i++) seed[i] = (uint8_t)(i * 3 + 1);
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_ML_KEM_KEY_PAIR);
    psa_set_key_bits(&a, 512);
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&a, PSA_ALG_ML_KEM);
    mbedtls_svc_key_id_t key = PSA_KEY_ID_NULL;
    CK("kem_import", import_key(&a, seed, 64, &key) == PSA_SUCCESS);
    psa_key_attributes_t oa = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&oa, PSA_KEY_TYPE_DERIVE);
    psa_set_key_usage_flags(&oa, PSA_KEY_USAGE_EXPORT);
    mbedtls_svc_key_id_t o1 = PSA_KEY_ID_NULL, o2 = PSA_KEY_ID_NULL;
    uint8_t ct[768];
    size_t ctlen = 0;
    CK("kem_encapsulate", encapsulate(key, PSA_ALG_ML_KEM, &oa, &o1,
      ct, sizeof(ct), &ctlen) == PSA_SUCCESS && ctlen == 768);
    CK("kem_decapsulate", decapsulate(key, PSA_ALG_ML_KEM, ct, ctlen,
      &oa, &o2) == PSA_SUCCESS);
    uint8_t s1[32], s2[32];
    size_t l1 = 0, l2 = 0;
    export_key(o1, s1, 32, &l1);
    export_key(o2, s2, 32, &l2);
    CK("kem_secret_agreement", l1 == 32 && l2 == 32 && memcmp(s1, s2, 32) == 0);
    destroy(o1);
    destroy(o2);
    destroy(key);
  }

  /* ML-DSA-44 hedged sign / verify. */
  {
    uint8_t seed[32];
    for (int i = 0; i < 32; i++) seed[i] = (uint8_t)(0x40 + i);
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_ML_DSA_KEY_PAIR);
    psa_set_key_bits(&a, 128);
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_SIGN_MESSAGE |
                            PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&a, PSA_ALG_ML_DSA);
    mbedtls_svc_key_id_t key = PSA_KEY_ID_NULL;
    CK("dsa_import", import_key(&a, seed, 32, &key) == PSA_SUCCESS);
    static const uint8_t msg[] = "dlopen pqc";
    uint8_t sig[2420];
    size_t siglen = 0;
    CK("dsa_sign", sign(key, PSA_ALG_ML_DSA, msg, sizeof(msg) - 1,
      sig, sizeof(sig), &siglen) == PSA_SUCCESS && siglen == 2420);
    CK("dsa_verify", verify(key, PSA_ALG_ML_DSA, msg, sizeof(msg) - 1,
      sig, siglen) == PSA_SUCCESS);
    destroy(key);
  }
  DONE();
}
