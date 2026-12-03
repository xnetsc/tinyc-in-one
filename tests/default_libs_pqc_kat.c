/* Known-answer tests for the bundled post-quantum library,
 * at the vendored-implementation level.
 *
 * Two kinds of vectors (tests/default_libs_pqc_vectors.h):
 *
 * - The FIPS 203 / FIPS 204 nistkat streams, reproduced exactly
 *   as the PQClean harness prints them (AES-256 CTR DRBG seeded
 *   with 0..47, one key pair, one encapsulation or signature);
 *   the SHA-256 of each stream must equal the value published
 *   in the corresponding PQClean META.yml.
 *
 * - A subset of the ACVP internal-projection vectors, checked
 *   through the derand entry points (and, for ML-DSA key
 *   generation and deterministic signing, through a scripted
 *   randombytes source: the seed, or zero coins).
 *
 * This program provides its own randombytes (the KAT DRBG);
 * it does not link the PSA slice of libpqc.a.
 *
 * After each ML-DSA nistkat stream it also prints a "## capture"
 * section (not part of the hashed stream): the key seed, public
 * key, message and deterministic signature of that stream, for
 * tests/default_libs_pqc.c to check the PSA layer against.
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#include "mbedtls/aes.h"
#include "mbedtls/sha256.h"

/* Renames randombytes to PQCLEAN_randombytes, matching the
 * vendored code. */
#include "randombytes.h"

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

/* ------------------------------------------------------------------ */
/* AES-256 CTR DRBG (the NIST KAT DRBG, as in the PQClean harness)     */

static uint8_t drbg_key[32];
static uint8_t drbg_v[16];

static void aes256_ecb(const uint8_t *key, const uint8_t *in, uint8_t *out)
{
    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    mbedtls_aes_setkey_enc(&ctx, key, 256);
    mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_ENCRYPT, in, out);
    mbedtls_aes_free(&ctx);
}

static void drbg_update(const uint8_t *provided)
{
    uint8_t temp[48];
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 15; j >= 0; j--) {
            if (drbg_v[j] == 0xff) {
                drbg_v[j] = 0x00;
            } else {
                drbg_v[j]++;
                break;
            }
        }
        aes256_ecb(drbg_key, drbg_v, temp + 16 * i);
    }
    if (provided != NULL) {
        for (i = 0; i < 48; i++) {
            temp[i] ^= provided[i];
        }
    }
    memcpy(drbg_key, temp, 32);
    memcpy(drbg_v, temp + 32, 16);
}

static void nist_kat_init(const uint8_t *entropy_input)
{
    memset(drbg_key, 0, 32);
    memset(drbg_v, 0, 16);
    drbg_update(entropy_input);
}

static void drbg_randombytes(uint8_t *buf, size_t n)
{
    uint8_t block[16];
    size_t i = 0;
    int j;
    while (n > 0) {
        for (j = 15; j >= 0; j--) {
            if (drbg_v[j] == 0xff) {
                drbg_v[j] = 0x00;
            } else {
                drbg_v[j]++;
                break;
            }
        }
        aes256_ecb(drbg_key, drbg_v, block);
        if (n > 15) {
            memcpy(buf + i, block, 16);
            i += 16;
            n -= 16;
        } else {
            memcpy(buf + i, block, n);
            n = 0;
        }
    }
    drbg_update(NULL);
}

/* ------------------------------------------------------------------ */
/* The randombytes source the vendored code links against.             */

#define RB_DRBG 0
#define RB_ZERO 1
#define RB_SCRIPT 2
static int rb_mode = RB_DRBG;
static const uint8_t *rb_script;
static size_t rb_script_len, rb_script_pos;

int randombytes(uint8_t *out, size_t n)
{
    if (rb_mode == RB_ZERO) {
        memset(out, 0, n);
        return 0;
    }
    if (rb_mode == RB_SCRIPT) {
        if (n > rb_script_len - rb_script_pos) {
            return -1;
        }
        memcpy(out, rb_script + rb_script_pos, n);
        rb_script_pos += n;
        return 0;
    }
    drbg_randombytes(out, n);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Hashed stream output (byte-identical to the PQClean nistkat)        */

static mbedtls_sha256_context kat_hash;

static void emit(const char *s)
{
    fputs(s, stdout);
    mbedtls_sha256_update(&kat_hash, (const uint8_t *) s, strlen(s));
}

static void emit_bstr(const char *label, const uint8_t *a, size_t len)
{
    size_t i;
    char tmp[4];
    emit(label);
    if (len == 0) {
        emit("00");
    }
    for (i = 0; i < len; i++) {
        snprintf(tmp, sizeof(tmp), "%02X", a[i]);
        emit(tmp);
    }
    emit("\n");
}

static void hash_start(void)
{
    mbedtls_sha256_init(&kat_hash);
    mbedtls_sha256_starts(&kat_hash, 0);
}

static int hash_matches(const char *expected)
{
    uint8_t digest[32];
    char hex[65];
    int i;
    mbedtls_sha256_finish(&kat_hash, digest);
    mbedtls_sha256_free(&kat_hash);
    for (i = 0; i < 32; i++) {
        snprintf(hex + 2 * i, 3, "%02x", digest[i]);
    }
    hex[64] = '\0';
    return strcmp(hex, expected) == 0;
}

static void print_hex_line(const char *label, const uint8_t *a, size_t len)
{
    size_t i;
    printf("%s = ", label);
    for (i = 0; i < len; i++) {
        printf("%02x", a[i]);
    }
    printf("\n");
}

/* ------------------------------------------------------------------ */
/* Vendored entry points (names from the vendored headers)             */

#define KEM_PROTOS(NS) \
    int NS##_crypto_kem_keypair(uint8_t *, uint8_t *); \
    int NS##_crypto_kem_keypair_derand(uint8_t *, uint8_t *, const uint8_t *); \
    int NS##_crypto_kem_enc(uint8_t *, uint8_t *, const uint8_t *); \
    int NS##_crypto_kem_enc_derand(uint8_t *, uint8_t *, const uint8_t *, const uint8_t *); \
    int NS##_crypto_kem_dec(uint8_t *, const uint8_t *, const uint8_t *)
KEM_PROTOS(PQCLEAN_MLKEM512_CLEAN);
KEM_PROTOS(PQCLEAN_MLKEM768_CLEAN);
KEM_PROTOS(PQCLEAN_MLKEM1024_CLEAN);

#define DSA_PROTOS(NS) \
    int NS##_crypto_sign_keypair(uint8_t *, uint8_t *); \
    int NS##_crypto_sign(uint8_t *, size_t *, const uint8_t *, size_t, const uint8_t *); \
    int NS##_crypto_sign_open(uint8_t *, size_t *, const uint8_t *, size_t, const uint8_t *); \
    int NS##_crypto_sign_signature_ctx(uint8_t *, size_t *, const uint8_t *, size_t, const uint8_t *, size_t, const uint8_t *); \
    int NS##_crypto_sign_verify_ctx(const uint8_t *, size_t, const uint8_t *, size_t, const uint8_t *, size_t, const uint8_t *)
DSA_PROTOS(PQCLEAN_MLDSA44_CLEAN);
DSA_PROTOS(PQCLEAN_MLDSA65_CLEAN);
DSA_PROTOS(PQCLEAN_MLDSA87_CLEAN);

/* ------------------------------------------------------------------ */
/* ML-KEM                                                              */

struct kem_api {
    const char *name;
    const char *capture_name;
    int (*keypair)(uint8_t *, uint8_t *);
    int (*keypair_derand)(uint8_t *, uint8_t *, const uint8_t *);
    int (*enc)(uint8_t *, uint8_t *, const uint8_t *);
    int (*enc_derand)(uint8_t *, uint8_t *, const uint8_t *, const uint8_t *);
    int (*dec)(uint8_t *, const uint8_t *, const uint8_t *);
    size_t pk, sk, ct;
    const char *nistkat_sha256;
    const struct pqc_acvp_kem_keygen_case *keygen;
    const struct pqc_acvp_kem_encap_case *encap;
    const struct pqc_acvp_kem_decap_case *decap;
};

static uint8_t buf_pk[2592], buf_sk[4896], buf_ct[1568];
static uint8_t buf_ss1[32], buf_ss2[32];

static void kat_kem(const struct kem_api *a)
{
    uint8_t entropy_input[48];
    uint8_t seed[48];
    char name[64];
    int i;

    for (i = 0; i < 48; i++) {
        entropy_input[i] = (uint8_t) i;
    }
    rb_mode = RB_DRBG;
    nist_kat_init(entropy_input);
    hash_start();
    emit("count = 0\n");
    randombytes(seed, 48);
    emit_bstr("seed = ", seed, 48);
    nist_kat_init(seed);
    if (a->keypair(buf_pk, buf_sk) != 0) {
        check(0, a->name);
        return;
    }
    emit_bstr("pk = ", buf_pk, a->pk);
    emit_bstr("sk = ", buf_sk, a->sk);
    if (a->enc(buf_ct, buf_ss1, buf_pk) != 0) {
        check(0, a->name);
        return;
    }
    emit_bstr("ct = ", buf_ct, a->ct);
    emit_bstr("ss = ", buf_ss1, 32);
    if (a->dec(buf_ss2, buf_ct, buf_sk) != 0 ||
        memcmp(buf_ss1, buf_ss2, 32) != 0) {
        check(0, a->name);
        return;
    }
    snprintf(name, sizeof(name), "nistkat %s", a->name);
    check(hash_matches(a->nistkat_sha256), name);

    /* Capture for the PSA-level test: the (d, z) seed pair of
     * this stream (the first DRBG draw inside keypair), with
     * the stream's ek, ciphertext and shared secret. */
    {
        uint8_t dz[64];
        nist_kat_init(seed);
        rb_mode = RB_DRBG;
        randombytes(dz, 64);
        printf("## capture %s\n", a->capture_name);
        print_hex_line("dz", dz, 64);
        print_hex_line("ek", buf_pk, a->pk);
        print_hex_line("ct", buf_ct, a->ct);
        print_hex_line("ss", buf_ss1, 32);
    }

    /* ACVP keyGen: keypair_derand(d || z) == (ek, dk) */
    {
        int ok = 1;
        uint8_t coins[64];
        for (i = 0; i < 2; i++) {
            memcpy(coins, a->keygen[i].d, 32);
            memcpy(coins + 32, a->keygen[i].z, 32);
            if (a->keypair_derand(buf_pk, buf_sk, coins) != 0 ||
                memcmp(buf_pk, a->keygen[i].ek, a->pk) != 0 ||
                memcmp(buf_sk, a->keygen[i].dk, a->sk) != 0) {
                ok = 0;
            }
        }
        snprintf(name, sizeof(name), "acvp keygen %s", a->name);
        check(ok, name);
    }
    /* ACVP encap: enc_derand(ek, m) == (c, k); decap: dec(dk, c) == k */
    {
        int ok = 1;
        for (i = 0; i < 2; i++) {
            if (a->enc_derand(buf_ct, buf_ss1, a->encap[i].ek,
                              a->encap[i].m) != 0 ||
                memcmp(buf_ct, a->encap[i].c, a->ct) != 0 ||
                memcmp(buf_ss1, a->encap[i].k, 32) != 0) {
                ok = 0;
            }
            if (a->dec(buf_ss2, a->decap[i].c, a->decap[i].dk) != 0 ||
                memcmp(buf_ss2, a->decap[i].k, 32) != 0) {
                ok = 0;
            }
        }
        snprintf(name, sizeof(name), "acvp encapdecap %s", a->name);
        check(ok, name);
    }
}

/* ------------------------------------------------------------------ */
/* ML-DSA                                                              */

struct dsa_api {
    const char *name;
    const char *capture_name;
    int (*keypair)(uint8_t *, uint8_t *);
    int (*sign)(uint8_t *, size_t *, const uint8_t *, size_t, const uint8_t *);
    int (*open)(uint8_t *, size_t *, const uint8_t *, size_t, const uint8_t *);
    int (*sign_ctx)(uint8_t *, size_t *, const uint8_t *, size_t,
                    const uint8_t *, size_t, const uint8_t *);
    int (*verify_ctx)(const uint8_t *, size_t, const uint8_t *, size_t,
                      const uint8_t *, size_t, const uint8_t *);
    size_t pk, sk, sig;
    const char *nistkat_sha256;
    const struct pqc_acvp_dsa_keygen_case *keygen;
    const struct pqc_acvp_dsa_siggen_case *siggen;
    const struct pqc_acvp_dsa_sigver_case *sigver;
};

static uint8_t buf_sm[33 + 4627];
static uint8_t buf_sig[4627];

static void kat_dsa(const struct dsa_api *a)
{
    uint8_t entropy_input[48];
    uint8_t seed[48];
    uint8_t m[33];
    size_t smlen = 0, mlen1 = 0;
    char name[64];
    char tmp[32];
    int i;

    for (i = 0; i < 48; i++) {
        entropy_input[i] = (uint8_t) i;
    }
    rb_mode = RB_DRBG;
    nist_kat_init(entropy_input);
    hash_start();
    emit("count = 0\n");
    randombytes(seed, 48);
    emit_bstr("seed = ", seed, 48);
    emit("mlen = 33\n");
    randombytes(m, 33);
    emit_bstr("msg = ", m, 33);
    nist_kat_init(seed);
    if (a->keypair(buf_pk, buf_sk) != 0) {
        check(0, a->name);
        return;
    }
    emit_bstr("pk = ", buf_pk, a->pk);
    emit_bstr("sk = ", buf_sk, a->sk);
    if (a->sign(buf_sm, &smlen, m, 33, buf_sk) != 0) {
        check(0, a->name);
        return;
    }
    snprintf(tmp, sizeof(tmp), "smlen = %zu\n", smlen);
    emit(tmp);
    emit_bstr("sm = ", buf_sm, smlen);
    if (a->open(buf_sm, &mlen1, buf_sm, smlen, buf_pk) != 0 ||
        mlen1 != 33 || memcmp(m, buf_sm, 33) != 0) {
        check(0, a->name);
        return;
    }
    snprintf(name, sizeof(name), "nistkat %s", a->name);
    check(hash_matches(a->nistkat_sha256), name);

    /* Capture for the PSA-level test: the key seed of this
     * stream (the first DRBG draw inside keypair), and the
     * deterministic signature over the stream's message. */
    {
        uint8_t xi[32];
        size_t dlen = 0;
        nist_kat_init(seed);
        rb_mode = RB_DRBG;
        randombytes(xi, 32);
        rb_mode = RB_ZERO;
        if (a->sign_ctx(buf_sig, &dlen, m, 33, NULL, 0, buf_sk) == 0 &&
            dlen == a->sig) {
            printf("## capture %s\n", a->capture_name);
            print_hex_line("xi", xi, 32);
            print_hex_line("pk", buf_pk, a->pk);
            print_hex_line("msg", m, 33);
            print_hex_line("detsig", buf_sig, dlen);
        } else {
            snprintf(name, sizeof(name), "capture %s", a->name);
            check(0, name);
        }
        rb_mode = RB_DRBG;
    }

    /* ACVP keyGen: keypair with the seed scripted into
     * randombytes == (pk, sk) */
    {
        int ok = 1;
        for (i = 0; i < 2; i++) {
            rb_mode = RB_SCRIPT;
            rb_script = a->keygen[i].seed;
            rb_script_len = 32;
            rb_script_pos = 0;
            if (a->keypair(buf_pk, buf_sk) != 0 ||
                rb_script_pos != 32 ||
                memcmp(buf_pk, a->keygen[i].pk, a->pk) != 0 ||
                memcmp(buf_sk, a->keygen[i].sk, a->sk) != 0) {
                ok = 0;
            }
        }
        rb_mode = RB_DRBG;
        snprintf(name, sizeof(name), "acvp keygen %s", a->name);
        check(ok, name);
    }
    /* ACVP sigGen (deterministic): sign_ctx with zero coins */
    {
        int ok = 1;
        size_t slen = 0;
        for (i = 0; i < 2; i++) {
            rb_mode = RB_ZERO;
            if (a->sign_ctx(buf_sig, &slen, a->siggen[i].msg,
                            a->siggen[i].msg_len, a->siggen[i].ctx,
                            a->siggen[i].ctx_len, a->siggen[i].sk) != 0 ||
                slen != a->sig ||
                memcmp(buf_sig, a->siggen[i].sig, a->sig) != 0) {
                ok = 0;
            }
        }
        rb_mode = RB_DRBG;
        snprintf(name, sizeof(name), "acvp siggen %s", a->name);
        check(ok, name);
    }
    /* ACVP sigVer */
    {
        int ok = 1;
        for (i = 0; i < 2; i++) {
            int rc;
            rc = a->verify_ctx(a->sigver[i].sig, a->sig,
                               a->sigver[i].msg, a->sigver[i].msg_len,
                               a->sigver[i].ctx, a->sigver[i].ctx_len,
                               a->sigver[i].pk);
            if ((rc == 0) != a->sigver[i].passed) {
                ok = 0;
            }
        }
        snprintf(name, sizeof(name), "acvp sigver %s", a->name);
        check(ok, name);
    }
}

/* ------------------------------------------------------------------ */

#define KEM_API(NS, NAME, CAP, PK, SK, CT, SHA, KG, EN, DE) \
    { NAME, CAP, NS##_crypto_kem_keypair, NS##_crypto_kem_keypair_derand, \
      NS##_crypto_kem_enc, NS##_crypto_kem_enc_derand, NS##_crypto_kem_dec, \
      PK, SK, CT, SHA, KG, EN, DE }
#define DSA_API(NS, NAME, CAP, PK, SK, SIG, SHA, KG, SG, SV) \
    { NAME, CAP, NS##_crypto_sign_keypair, NS##_crypto_sign, \
      NS##_crypto_sign_open, NS##_crypto_sign_signature_ctx, \
      NS##_crypto_sign_verify_ctx, PK, SK, SIG, SHA, KG, SG, SV }

int main(void)
{
    static const struct kem_api kems[3] = {
        KEM_API(PQCLEAN_MLKEM512_CLEAN, "ml-kem-512", "mlkem512", 800, 1632, 768,
                pqc_nistkat_sha256_mlkem512,
                acvp_mlkem512_keygen, acvp_mlkem512_encap, acvp_mlkem512_decap),
        KEM_API(PQCLEAN_MLKEM768_CLEAN, "ml-kem-768", "mlkem768", 1184, 2400, 1088,
                pqc_nistkat_sha256_mlkem768,
                acvp_mlkem768_keygen, acvp_mlkem768_encap, acvp_mlkem768_decap),
        KEM_API(PQCLEAN_MLKEM1024_CLEAN, "ml-kem-1024", "mlkem1024", 1568, 3168, 1568,
                pqc_nistkat_sha256_mlkem1024,
                acvp_mlkem1024_keygen, acvp_mlkem1024_encap, acvp_mlkem1024_decap),
    };
    static const struct dsa_api dsas[3] = {
        DSA_API(PQCLEAN_MLDSA44_CLEAN, "ml-dsa-44", "mldsa44",
                1312, 2560, 2420, pqc_nistkat_sha256_mldsa44,
                acvp_mldsa44_keygen, acvp_mldsa44_siggen, acvp_mldsa44_sigver),
        DSA_API(PQCLEAN_MLDSA65_CLEAN, "ml-dsa-65", "mldsa65",
                1952, 4032, 3309, pqc_nistkat_sha256_mldsa65,
                acvp_mldsa65_keygen, acvp_mldsa65_siggen, acvp_mldsa65_sigver),
        DSA_API(PQCLEAN_MLDSA87_CLEAN, "ml-dsa-87", "mldsa87",
                2592, 4896, 4627, pqc_nistkat_sha256_mldsa87,
                acvp_mldsa87_keygen, acvp_mldsa87_siggen, acvp_mldsa87_sigver),
    };
    int i;
    for (i = 0; i < 3; i++) {
        kat_kem(&kems[i]);
    }
    for (i = 0; i < 3; i++) {
        kat_dsa(&dsas[i]);
    }
    printf("done: %d failures\n", failures);
    return failures != 0;
}
