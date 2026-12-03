/* PSA-level tests for the bundled post-quantum library:
 * ML-KEM and ML-DSA through the psa/crypto.h entry points of
 * libpqc.a, against ACVP vectors and the deterministic-signature
 * capture of the FIPS 204 nistkat streams
 * (tests/default_libs_pqc_vectors.h), plus round trips and the
 * error surface.
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#include "psa/crypto.h"

#include "default_libs_pqc_vectors.h"

static int failures;
static void check(int cond, const char *name)
{
    if (cond) {
        printf("ok %s\n", name);
    } else {
        printf("FAIL %s\n", name);
        failures++;
    }
}

static psa_key_attributes_t key_attrs(psa_key_type_t type, size_t bits,
                                      psa_key_usage_t usage,
                                      psa_algorithm_t alg)
{
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, type);
    psa_set_key_bits(&a, bits);
    psa_set_key_usage_flags(&a, usage);
    psa_set_key_algorithm(&a, alg);
    return a;
}

static psa_key_attributes_t out_attrs(void)
{
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_DERIVE);
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_EXPORT);
    return a;
}

/* ------------------------------------------------------------------ */

struct kem_set {
    const char *name;
    size_t bits;
    size_t ek, ct;
    const struct pqc_acvp_kem_keygen_case *keygen;
    const struct pqc_psa_capture_kem_case *capture;
};

static void test_kem(const struct kem_set *s)
{
    char name[64];
    psa_status_t st;
    mbedtls_svc_key_id_t key = PSA_KEY_ID_NULL;
    mbedtls_svc_key_id_t pub = PSA_KEY_ID_NULL;
    mbedtls_svc_key_id_t o1 = PSA_KEY_ID_NULL, o2 = PSA_KEY_ID_NULL;
    uint8_t coins[64];
    uint8_t buf[3168];
    uint8_t ct[1568];
    uint8_t sec1[32], sec2[32];
    size_t len = 0, ctlen = 0;
    psa_key_attributes_t a;

    /* ACVP keyGen: import (d || z), public export == ek,
     * private export == (d || z) */
    memcpy(coins, s->keygen[0].d, 32);
    memcpy(coins + 32, s->keygen[0].z, 32);
    a = key_attrs(PSA_KEY_TYPE_ML_KEM_KEY_PAIR, s->bits,
                  PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT |
                  PSA_KEY_USAGE_EXPORT, PSA_ALG_ML_KEM);
    st = psa_import_key(&a, coins, 64, &key);
    snprintf(name, sizeof(name), "%s acvp import", s->name);
    check(st == PSA_SUCCESS, name);
    st = psa_export_public_key(key, buf, sizeof(buf), &len);
    snprintf(name, sizeof(name), "%s acvp ek", s->name);
    check(st == PSA_SUCCESS && len == s->ek &&
          memcmp(buf, s->keygen[0].ek, s->ek) == 0, name);
    st = psa_export_key(key, buf, sizeof(buf), &len);
    snprintf(name, sizeof(name), "%s acvp seed export", s->name);
    check(st == PSA_SUCCESS && len == 64 && memcmp(buf, coins, 64) == 0,
          name);

    /* Decapsulation against the nistkat stream of this set:
     * import the stream's (d, z), decapsulate its ciphertext,
     * the shared secret must equal the stream's */
    {
        mbedtls_svc_key_id_t ckey = PSA_KEY_ID_NULL;
        psa_key_attributes_t oa = out_attrs();
        a = key_attrs(PSA_KEY_TYPE_ML_KEM_KEY_PAIR, s->bits,
                      PSA_KEY_USAGE_DECRYPT | PSA_KEY_USAGE_EXPORT,
                      PSA_ALG_ML_KEM);
        st = psa_import_key(&a, s->capture->dz, 64, &ckey);
        snprintf(name, sizeof(name), "%s capture import", s->name);
        check(st == PSA_SUCCESS, name);
        st = psa_export_public_key(ckey, buf, sizeof(buf), &len);
        snprintf(name, sizeof(name), "%s capture ek", s->name);
        check(st == PSA_SUCCESS && len == s->ek &&
              memcmp(buf, s->capture->ek, s->ek) == 0, name);
        st = psa_decapsulate(ckey, PSA_ALG_ML_KEM, s->capture->ct, s->ct,
                             &oa, &o1);
        snprintf(name, sizeof(name), "%s capture decap", s->name);
        check(st == PSA_SUCCESS, name);
        st = psa_export_key(o1, sec1, 32, &len);
        check(st == PSA_SUCCESS && len == 32 &&
              memcmp(sec1, s->capture->ss, 32) == 0, name);
        psa_destroy_key(o1);
        psa_destroy_key(ckey);
        o1 = PSA_KEY_ID_NULL;
    }

    /* Import the ACVP encapsulation key as a public key with
     * the size left to inference; encapsulate with it and
     * decapsulate with the pair: the secrets must agree. */
    a = key_attrs(PSA_KEY_TYPE_ML_KEM_PUBLIC_KEY, 0,
                  PSA_KEY_USAGE_ENCRYPT, PSA_ALG_ML_KEM);
    st = psa_import_key(&a, s->keygen[0].ek, s->ek, &pub);
    snprintf(name, sizeof(name), "%s pub import (inferred bits)", s->name);
    check(st == PSA_SUCCESS, name);
    {
        psa_key_attributes_t oa = out_attrs();
        st = psa_encapsulate(pub, PSA_ALG_ML_KEM, &oa, &o1,
                             ct, sizeof(ct), &ctlen);
        snprintf(name, sizeof(name), "%s encapsulate", s->name);
        check(st == PSA_SUCCESS && ctlen == s->ct, name);
        st = psa_decapsulate(key, PSA_ALG_ML_KEM, ct, ctlen, &oa, &o2);
        snprintf(name, sizeof(name), "%s decapsulate", s->name);
        check(st == PSA_SUCCESS, name);
        psa_export_key(o1, sec1, 32, &len);
        psa_export_key(o2, sec2, 32, &len);
        snprintf(name, sizeof(name), "%s secret agreement", s->name);
        check(memcmp(sec1, sec2, 32) == 0, name);
        psa_destroy_key(o1);
        psa_destroy_key(o2);
        o1 = o2 = PSA_KEY_ID_NULL;
    }

    /* Implicit rejection: a tampered ciphertext decapsulates
     * successfully to a different secret */
    {
        psa_key_attributes_t oa = out_attrs();
        ct[0] ^= 0x01;
        st = psa_decapsulate(key, PSA_ALG_ML_KEM, ct, ctlen, &oa, &o1);
        snprintf(name, sizeof(name), "%s implicit rejection", s->name);
        check(st == PSA_SUCCESS, name);
        psa_export_key(o1, sec2, 32, &len);
        check(memcmp(sec1, sec2, 32) != 0, name);
        psa_destroy_key(o1);
        o1 = PSA_KEY_ID_NULL;
    }

    /* Generate a fresh pair and round-trip it */
    {
        mbedtls_svc_key_id_t gen = PSA_KEY_ID_NULL;
        psa_key_attributes_t oa = out_attrs();
        a = key_attrs(PSA_KEY_TYPE_ML_KEM_KEY_PAIR, s->bits,
                      PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT,
                      PSA_ALG_ML_KEM);
        st = psa_generate_key(&a, &gen);
        snprintf(name, sizeof(name), "%s generate", s->name);
        check(st == PSA_SUCCESS, name);
        st = psa_encapsulate(gen, PSA_ALG_ML_KEM, &oa, &o1,
                             ct, sizeof(ct), &ctlen);
        check(st == PSA_SUCCESS, name);
        st = psa_decapsulate(gen, PSA_ALG_ML_KEM, ct, ctlen, &oa, &o2);
        check(st == PSA_SUCCESS, name);
        psa_export_key(o1, sec1, 32, &len);
        psa_export_key(o2, sec2, 32, &len);
        check(memcmp(sec1, sec2, 32) == 0, name);
        psa_destroy_key(o1);
        psa_destroy_key(o2);
        psa_destroy_key(gen);
    }

    psa_destroy_key(key);
    psa_destroy_key(pub);
}

/* ------------------------------------------------------------------ */

struct dsa_set {
    const char *name;
    size_t bits;
    size_t pk, sig;
    const struct pqc_acvp_dsa_keygen_case *keygen;
    const struct pqc_psa_capture_case *capture;
};

static void test_dsa(const struct dsa_set *s)
{
    char name[64];
    psa_status_t st;
    mbedtls_svc_key_id_t key = PSA_KEY_ID_NULL;
    mbedtls_svc_key_id_t pub = PSA_KEY_ID_NULL;
    uint8_t buf[2592];
    uint8_t sig[4627];
    size_t len = 0, siglen = 0;
    psa_key_attributes_t a;
    static const uint8_t msg[] = "post-quantum signatures";
    static const uint8_t ctx[] = "tinyc test context";

    /* ACVP keyGen: import the seed, public export == pk */
    a = key_attrs(PSA_KEY_TYPE_ML_DSA_KEY_PAIR, s->bits,
                  PSA_KEY_USAGE_SIGN_MESSAGE | PSA_KEY_USAGE_VERIFY_MESSAGE |
                  PSA_KEY_USAGE_EXPORT, PSA_ALG_ML_DSA);
    st = psa_import_key(&a, s->keygen[0].seed, 32, &key);
    snprintf(name, sizeof(name), "%s acvp import", s->name);
    check(st == PSA_SUCCESS, name);
    st = psa_export_public_key(key, buf, sizeof(buf), &len);
    snprintf(name, sizeof(name), "%s acvp pk", s->name);
    check(st == PSA_SUCCESS && len == s->pk &&
          memcmp(buf, s->keygen[0].pk, s->pk) == 0, name);

    /* Hedged sign / verify round trip */
    st = psa_sign_message(key, PSA_ALG_ML_DSA, msg, sizeof(msg) - 1,
                          sig, sizeof(sig), &siglen);
    snprintf(name, sizeof(name), "%s hedged sign", s->name);
    check(st == PSA_SUCCESS && siglen == s->sig, name);
    st = psa_verify_message(key, PSA_ALG_ML_DSA, msg, sizeof(msg) - 1,
                            sig, siglen);
    snprintf(name, sizeof(name), "%s hedged verify", s->name);
    check(st == PSA_SUCCESS, name);

    /* Context round trip; the wrong context must not verify */
    st = psa_sign_message_with_context(key, PSA_ALG_ML_DSA,
                                       msg, sizeof(msg) - 1,
                                       ctx, sizeof(ctx) - 1,
                                       sig, sizeof(sig), &siglen);
    snprintf(name, sizeof(name), "%s ctx sign", s->name);
    check(st == PSA_SUCCESS, name);
    st = psa_verify_message_with_context(key, PSA_ALG_ML_DSA,
                                         msg, sizeof(msg) - 1,
                                         ctx, sizeof(ctx) - 1,
                                         sig, siglen);
    snprintf(name, sizeof(name), "%s ctx verify", s->name);
    check(st == PSA_SUCCESS, name);
    st = psa_verify_message_with_context(key, PSA_ALG_ML_DSA,
                                         msg, sizeof(msg) - 1,
                                         NULL, 0, sig, siglen);
    snprintf(name, sizeof(name), "%s wrong ctx rejected", s->name);
    check(st == PSA_ERROR_INVALID_SIGNATURE, name);

    psa_destroy_key(key);
    key = PSA_KEY_ID_NULL;

    /* Capture: the nistkat stream's key and message, signed
     * deterministically, must reproduce the captured signature
     * byte for byte; the captured public key imports and
     * verifies it too */
    a = key_attrs(PSA_KEY_TYPE_ML_DSA_KEY_PAIR, s->bits,
                  PSA_KEY_USAGE_SIGN_MESSAGE | PSA_KEY_USAGE_VERIFY_MESSAGE,
                  PSA_ALG_DETERMINISTIC_ML_DSA);
    st = psa_import_key(&a, s->capture->xi, 32, &key);
    snprintf(name, sizeof(name), "%s capture import", s->name);
    check(st == PSA_SUCCESS, name);
    st = psa_sign_message(key, PSA_ALG_DETERMINISTIC_ML_DSA,
                          s->capture->msg, s->capture->msg_len,
                          sig, sizeof(sig), &siglen);
    snprintf(name, sizeof(name), "%s capture det sign", s->name);
    check(st == PSA_SUCCESS && siglen == s->sig &&
          memcmp(sig, s->capture->detsig, s->sig) == 0, name);
    a = key_attrs(PSA_KEY_TYPE_ML_DSA_PUBLIC_KEY, s->bits,
                  PSA_KEY_USAGE_VERIFY_MESSAGE, PSA_ALG_ML_DSA);
    st = psa_import_key(&a, s->capture->pk, s->pk, &pub);
    snprintf(name, sizeof(name), "%s capture pub import", s->name);
    check(st == PSA_SUCCESS, name);
    st = psa_verify_message(pub, PSA_ALG_ML_DSA,
                            s->capture->msg, s->capture->msg_len,
                            s->capture->detsig, s->sig);
    snprintf(name, sizeof(name), "%s capture verify", s->name);
    check(st == PSA_SUCCESS, name);

    psa_destroy_key(key);
    psa_destroy_key(pub);
}

/* ------------------------------------------------------------------ */

static void test_errors(void)
{
    psa_status_t st;
    mbedtls_svc_key_id_t key = PSA_KEY_ID_NULL;
    uint8_t seed[64];
    uint8_t buf[2048];
    uint8_t ct[1568];
    size_t len = 0, ctlen = 0;
    psa_key_attributes_t a;
    memset(seed, 0x5a, sizeof(seed));

    /* Use before psa_crypto_init would be BAD_STATE; the suite
     * inits first thing in main, so that case is covered there. */

    /* Import with a truncated seed */
    a = key_attrs(PSA_KEY_TYPE_ML_KEM_KEY_PAIR, 768,
                  PSA_KEY_USAGE_DECRYPT, PSA_ALG_ML_KEM);
    st = psa_import_key(&a, seed, 63, &key);
    check(st == PSA_ERROR_INVALID_ARGUMENT, "err import short seed");

    /* Import a public key whose size contradicts the bits */
    a = key_attrs(PSA_KEY_TYPE_ML_KEM_PUBLIC_KEY, 512,
                  PSA_KEY_USAGE_ENCRYPT, PSA_ALG_ML_KEM);
    st = psa_import_key(&a, buf, 1184, &key);
    check(st == PSA_ERROR_INVALID_ARGUMENT, "err import size/bits clash");

    /* Generate a public-only key */
    a = key_attrs(PSA_KEY_TYPE_ML_DSA_PUBLIC_KEY, 192, 0, PSA_ALG_ML_DSA);
    st = psa_generate_key(&a, &key);
    check(st == PSA_ERROR_INVALID_ARGUMENT, "err generate public type");

    /* A key without ENCRYPT usage cannot encapsulate; a key
     * with no policy algorithm permits nothing */
    a = key_attrs(PSA_KEY_TYPE_ML_KEM_KEY_PAIR, 768,
                  PSA_KEY_USAGE_DECRYPT | PSA_KEY_USAGE_EXPORT,
                  PSA_ALG_ML_KEM);
    st = psa_import_key(&a, seed, 64, &key);
    check(st == PSA_SUCCESS, "err setup import");
    {
        psa_key_attributes_t oa = out_attrs();
        mbedtls_svc_key_id_t o = PSA_KEY_ID_NULL;
        st = psa_encapsulate(key, PSA_ALG_ML_KEM, &oa, &o,
                             ct, sizeof(ct), &ctlen);
        check(st == PSA_ERROR_NOT_PERMITTED, "err encapsulate usage");
    }
    {
        psa_key_attributes_t oa = out_attrs();
        mbedtls_svc_key_id_t o = PSA_KEY_ID_NULL;
        st = psa_decapsulate(key, PSA_ALG_ML_KEM, ct, 999, &oa, &o);
        check(st == PSA_ERROR_INVALID_ARGUMENT, "err decapsulate ct size");
    }
    /* Export is in the usage flags here; remove it on a fresh
     * key and export must be refused */
    psa_destroy_key(key);
    key = PSA_KEY_ID_NULL;
    a = key_attrs(PSA_KEY_TYPE_ML_KEM_KEY_PAIR, 768,
                  PSA_KEY_USAGE_DECRYPT, PSA_ALG_ML_KEM);
    st = psa_import_key(&a, seed, 64, &key);
    check(st == PSA_SUCCESS, "err setup import 2");
    st = psa_export_key(key, buf, sizeof(buf), &len);
    check(st == PSA_ERROR_NOT_PERMITTED, "err export usage");
    psa_destroy_key(key);
    key = PSA_KEY_ID_NULL;

    /* No policy algorithm: import succeeds, every use refused */
    a = key_attrs(PSA_KEY_TYPE_ML_DSA_KEY_PAIR, 192,
                  PSA_KEY_USAGE_SIGN_MESSAGE, PSA_ALG_NONE);
    st = psa_import_key(&a, seed, 32, &key);
    check(st == PSA_SUCCESS, "err setup import 3");
    {
        uint8_t sig[3309];
        size_t siglen = 0;
        st = psa_sign_message(key, PSA_ALG_ML_DSA,
                              (const uint8_t *) "x", 1,
                              sig, sizeof(sig), &siglen);
        check(st == PSA_ERROR_NOT_PERMITTED, "err sign no policy");
    }
    /* sign_hash: pure ML-DSA cannot take a precomputed hash;
     * HashML-DSA is declared but not provided */
    {
        uint8_t sig[3309];
        size_t siglen = 0;
        uint8_t hash[32] = { 0 };
        st = psa_sign_hash(key, PSA_ALG_ML_DSA, hash, 32,
                           sig, sizeof(sig), &siglen);
        check(st == PSA_ERROR_INVALID_ARGUMENT, "err sign_hash pure");
        st = psa_sign_hash(key, PSA_ALG_HASH_ML_DSA(PSA_ALG_SHA_256),
                           hash, 32, sig, sizeof(sig), &siglen);
        check(st == PSA_ERROR_NOT_SUPPORTED, "err sign_hash hashmldsa");
    }
    /* Context longer than 255 bytes */
    {
        uint8_t sig[3309];
        size_t siglen = 0;
        uint8_t bigctx[256];
        psa_key_attributes_t a2 = key_attrs(
            PSA_KEY_TYPE_ML_DSA_KEY_PAIR, 192, PSA_KEY_USAGE_SIGN_MESSAGE,
            PSA_ALG_ML_DSA);
        mbedtls_svc_key_id_t k2 = PSA_KEY_ID_NULL;
        memset(bigctx, 0, sizeof(bigctx));
        st = psa_import_key(&a2, seed, 32, &k2);
        check(st == PSA_SUCCESS, "err setup import 4");
        st = psa_sign_message_with_context(k2, PSA_ALG_ML_DSA,
                                           (const uint8_t *) "x", 1,
                                           bigctx, sizeof(bigctx),
                                           sig, sizeof(sig), &siglen);
        check(st == PSA_ERROR_INVALID_ARGUMENT, "err ctx too long");
        psa_destroy_key(k2);
    }
    /* Attributes of a live key read back exactly */
    {
        psa_key_attributes_t got = PSA_KEY_ATTRIBUTES_INIT;
        st = psa_get_key_attributes(key, &got);
        check(st == PSA_SUCCESS &&
              psa_get_key_type(&got) == PSA_KEY_TYPE_ML_DSA_KEY_PAIR &&
              psa_get_key_bits(&got) == 192 &&
              psa_get_key_algorithm(&got) == PSA_ALG_NONE &&
              (psa_get_key_usage_flags(&got) & PSA_KEY_USAGE_SIGN_MESSAGE),
              "err attributes readback");
    }
    /* A destroyed key is gone */
    psa_destroy_key(key);
    key = PSA_KEY_ID_NULL;
    {
        psa_key_attributes_t got = PSA_KEY_ATTRIBUTES_INIT;
        st = psa_get_key_attributes(1, &got);
        check(st == PSA_ERROR_INVALID_HANDLE, "err destroyed handle");
    }
}

int main(void)
{
    static const struct kem_set kems[3] = {
        { "ml-kem-512", 512, 800, 768,
          acvp_mlkem512_keygen, &psa_capture_mlkem512 },
        { "ml-kem-768", 768, 1184, 1088,
          acvp_mlkem768_keygen, &psa_capture_mlkem768 },
        { "ml-kem-1024", 1024, 1568, 1568,
          acvp_mlkem1024_keygen, &psa_capture_mlkem1024 },
    };
    static const struct dsa_set dsas[3] = {
        { "ml-dsa-44", 128, 1312, 2420,
          acvp_mldsa44_keygen, &psa_capture_mldsa44 },
        { "ml-dsa-65", 192, 1952, 3309,
          acvp_mldsa65_keygen, &psa_capture_mldsa65 },
        { "ml-dsa-87", 256, 2592, 4627,
          acvp_mldsa87_keygen, &psa_capture_mldsa87 },
    };
    int i;
    psa_status_t st;

    /* Before init, operations report BAD_STATE */
    {
        psa_key_attributes_t a = key_attrs(PSA_KEY_TYPE_ML_KEM_KEY_PAIR,
                                           768, PSA_KEY_USAGE_DECRYPT,
                                           PSA_ALG_ML_KEM);
        mbedtls_svc_key_id_t k = PSA_KEY_ID_NULL;
        uint8_t seed[64] = { 0 };
        st = psa_import_key(&a, seed, 64, &k);
        check(st == PSA_ERROR_BAD_STATE, "pre-init bad state");
    }

    st = psa_crypto_init();
    check(st == PSA_SUCCESS, "init");
    check(PSA_ENCAPSULATE_CIPHERTEXT_SIZE(PSA_KEY_TYPE_ML_KEM_KEY_PAIR,
                                          512, PSA_ALG_ML_KEM) == 768 &&
          PSA_ENCAPSULATE_CIPHERTEXT_SIZE(PSA_KEY_TYPE_ML_KEM_KEY_PAIR,
                                          768, PSA_ALG_ML_KEM) == 1088 &&
          PSA_ENCAPSULATE_CIPHERTEXT_SIZE(PSA_KEY_TYPE_ML_KEM_KEY_PAIR,
                                          1024, PSA_ALG_ML_KEM) == 1568 &&
          PSA_ENCAPSULATE_CIPHERTEXT_MAX_SIZE == 1568,
          "encapsulate size macros");

    for (i = 0; i < 3; i++) {
        test_kem(&kems[i]);
    }
    for (i = 0; i < 3; i++) {
        test_dsa(&dsas[i]);
    }
    test_errors();
    printf("done: %d failures\n", failures);
    return failures != 0;
}
