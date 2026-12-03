/* Post-quantum library (libpqc), static-dependency form: the
 * main module declares libpqc in its needed list and calls
 * the PSA API directly.
 *
 * The byte-exact anchors are the FIPS 203 / FIPS 204 nistkat
 * streams of tests/default_libs_pqc_kat.c: the ML-DSA-65 key
 * seed and message of that stream, with SHA-256 digests of
 * the stream's public key and deterministic signature; and
 * the ML-KEM-768 seed pair, with the digest of its
 * encapsulation key. The digests are computed with the small
 * SHA-256 below (the guest links -lpqc alone: one PSA
 * provider per program). */
#include <stdio.h>
#include <string.h>
#include "guest_check.h"
#include <psa/crypto.h>

/* SHA-256 (FIPS 180-4), one-shot, for the anchor digests. */
static const uint32_t SHA256_K[64] = {
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
  0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
  0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
  0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
  0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
  0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
  0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
  0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
  0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};
#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha256_block(uint32_t st[8], const unsigned char *p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++)
    w[i] = ((uint32_t)p[4*i] << 24) | ((uint32_t)p[4*i+1] << 16) |
           ((uint32_t)p[4*i+2] << 8) | (uint32_t)p[4*i+3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = ROR32(w[i-15], 7) ^ ROR32(w[i-15], 18) ^ (w[i-15] >> 3);
    uint32_t s1 = ROR32(w[i-2], 17) ^ ROR32(w[i-2], 19) ^ (w[i-2] >> 10);
    w[i] = w[i-16] + s0 + w[i-7] + s1;
  }
  uint32_t a=st[0], b=st[1], c=st[2], d=st[3], e=st[4], f=st[5], g=st[6], h=st[7];
  for (int i = 0; i < 64; i++) {
    uint32_t S1 = ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25);
    uint32_t ch = (e & f) ^ (~e & g);
    uint32_t t1 = h + S1 + ch + SHA256_K[i] + w[i];
    uint32_t S0 = ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22);
    uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = S0 + mj;
    h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
  }
  st[0]+=a; st[1]+=b; st[2]+=c; st[3]+=d; st[4]+=e; st[5]+=f; st[6]+=g; st[7]+=h;
}
static void sha256_once(const unsigned char *in, size_t n, unsigned char out[32]) {
  uint32_t st[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
  const uint64_t total_bits = (uint64_t)n * 8;
  while (n >= 64) { sha256_block(st, in); in += 64; n -= 64; }
  unsigned char tail[128];
  memcpy(tail, in, n);
  size_t t = n;
  tail[t++] = 0x80;
  size_t blocks = (t <= 56) ? 64 : 128;
  memset(tail + t, 0, blocks - t);
  for (int i = 0; i < 8; i++)
    tail[blocks - 8 + i] = (unsigned char)(total_bits >> (56 - 8 * i));
  sha256_block(st, tail);
  if (blocks == 128) sha256_block(st, tail + 64);
  for (int i = 0; i < 8; i++) {
    out[4*i] = (unsigned char)(st[i] >> 24);
    out[4*i+1] = (unsigned char)(st[i] >> 16);
    out[4*i+2] = (unsigned char)(st[i] >> 8);
    out[4*i+3] = (unsigned char)st[i];
  }
}

static void hexof(const unsigned char *in, int n, char *out) {
  static const char *H = "0123456789abcdef";
  for (int i = 0; i < n; i++) { out[2*i] = H[in[i] >> 4]; out[2*i+1] = H[in[i] & 15]; }
  out[2*n] = 0;
}

static int sha256_hex_eq(const unsigned char *in, size_t n, const char *want) {
  unsigned char digest[32];
  char hex[65];
  sha256_once(in, n, digest);
  hexof(digest, 32, hex);
  return strcmp(hex, want) == 0;
}

static const unsigned char XI[32] = {
  0x7c, 0x99, 0x35, 0xa0, 0xb0, 0x76, 0x94, 0xaa, 0x0c, 0x6d, 0x10, 0xe4,
  0xdb, 0x6b, 0x1a, 0xdd, 0x2f, 0xd8, 0x1a, 0x25, 0xcc, 0xb1, 0x48, 0x03,
  0x2d, 0xcd, 0x73, 0x99, 0x36, 0x73, 0x7f, 0x2d
};
static const unsigned char MSG[33] = {
  0xd8, 0x1c, 0x4d, 0x8d, 0x73, 0x4f, 0xcb, 0xfb, 0xea, 0xde, 0x3d, 0x3f,
  0x8a, 0x03, 0x9f, 0xaa, 0x2a, 0x2c, 0x99, 0x57, 0xe8, 0x35, 0xad, 0x55,
  0xb2, 0x2e, 0x75, 0xbf, 0x57, 0xbb, 0x55, 0x6a, 0xc8
};
static const unsigned char DZ[64] = {
  0x7c, 0x99, 0x35, 0xa0, 0xb0, 0x76, 0x94, 0xaa, 0x0c, 0x6d, 0x10, 0xe4,
  0xdb, 0x6b, 0x1a, 0xdd, 0x2f, 0xd8, 0x1a, 0x25, 0xcc, 0xb1, 0x48, 0x03,
  0x2d, 0xcd, 0x73, 0x99, 0x36, 0x73, 0x7f, 0x2d, 0xb5, 0x05, 0xd7, 0xcf,
  0xad, 0x1b, 0x49, 0x74, 0x99, 0x32, 0x3c, 0x86, 0x86, 0x32, 0x5e, 0x47,
  0x92, 0xf2, 0x67, 0xaa, 0xfa, 0x3f, 0x87, 0xca, 0x60, 0xd0, 0x1c, 0xb5
};

int main(void) {
  CK("init", psa_crypto_init() == PSA_SUCCESS);

  /* ML-DSA-65: import the nistkat seed; the public key and
   * the deterministic signature over the nistkat message must
   * hash to the stream's digests. */
  {
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_ML_DSA_KEY_PAIR);
    psa_set_key_bits(&a, 192);
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_SIGN_MESSAGE |
                            PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&a, PSA_ALG_DETERMINISTIC_ML_DSA);
    mbedtls_svc_key_id_t key = PSA_KEY_ID_NULL;
    CK("dsa_import", psa_import_key(&a, XI, 32, &key) == PSA_SUCCESS);
    unsigned char pk[1952];
    size_t pklen = 0;
    CK("dsa_export_pub", psa_export_public_key(key, pk, sizeof(pk), &pklen) == PSA_SUCCESS && pklen == 1952);
    CK("dsa_pk_anchor", sha256_hex_eq(pk, pklen,
      "af4ff33e95424383ef62326bff2d309e353a60653c3f2a24e89821f7cdf442b0"));
    unsigned char sig[3309];
    size_t siglen = 0;
    CK("dsa_det_sign", psa_sign_message(key, PSA_ALG_DETERMINISTIC_ML_DSA,
      MSG, 33, sig, sizeof(sig), &siglen) == PSA_SUCCESS && siglen == 3309);
    CK("dsa_sig_anchor", sha256_hex_eq(sig, siglen,
      "fc5f18efeffbd79cf48519812ab31f9027202d4438f026ad3d8c147fd77ee003"));
    CK("dsa_verify", psa_verify_message(key, PSA_ALG_DETERMINISTIC_ML_DSA,
      MSG, 33, sig, siglen) == PSA_SUCCESS);
    sig[100] ^= 1;
    CK("dsa_tamper", psa_verify_message(key, PSA_ALG_DETERMINISTIC_ML_DSA,
      MSG, 33, sig, siglen) == PSA_ERROR_INVALID_SIGNATURE);
    psa_destroy_key(key);
  }

  /* ML-KEM-768: import the nistkat (d, z); the encapsulation
   * key must hash to the stream's digest. Then a generated
   * pair encapsulates and decapsulates to the same secret. */
  {
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_ML_KEM_KEY_PAIR);
    psa_set_key_bits(&a, 768);
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&a, PSA_ALG_ML_KEM);
    mbedtls_svc_key_id_t key = PSA_KEY_ID_NULL;
    CK("kem_import", psa_import_key(&a, DZ, 64, &key) == PSA_SUCCESS);
    unsigned char ek[1184];
    size_t eklen = 0;
    CK("kem_export_pub", psa_export_public_key(key, ek, sizeof(ek), &eklen) == PSA_SUCCESS && eklen == 1184);
    CK("kem_ek_anchor", sha256_hex_eq(ek, eklen,
      "86adbca81f4fee893e2fb58fb98aa2fe188f501fed268d7f4056f8c05c4e53c4"));
    psa_destroy_key(key);

    psa_key_attributes_t g = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&g, PSA_KEY_TYPE_ML_KEM_KEY_PAIR);
    psa_set_key_bits(&g, 768);
    psa_set_key_usage_flags(&g, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&g, PSA_ALG_ML_KEM);
    mbedtls_svc_key_id_t gen = PSA_KEY_ID_NULL;
    CK("kem_generate", psa_generate_key(&g, &gen) == PSA_SUCCESS);
    psa_key_attributes_t oa = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&oa, PSA_KEY_TYPE_DERIVE);
    psa_set_key_usage_flags(&oa, PSA_KEY_USAGE_EXPORT);
    mbedtls_svc_key_id_t o1 = PSA_KEY_ID_NULL, o2 = PSA_KEY_ID_NULL;
    unsigned char ct[1088];
    size_t ctlen = 0;
    CK("kem_encapsulate", psa_encapsulate(gen, PSA_ALG_ML_KEM, &oa, &o1,
      ct, sizeof(ct), &ctlen) == PSA_SUCCESS && ctlen == 1088);
    CK("kem_decapsulate", psa_decapsulate(gen, PSA_ALG_ML_KEM, ct, ctlen,
      &oa, &o2) == PSA_SUCCESS);
    unsigned char s1[32], s2[32];
    size_t l1 = 0, l2 = 0;
    psa_export_key(o1, s1, 32, &l1);
    psa_export_key(o2, s2, 32, &l2);
    CK("kem_secret_agreement", l1 == 32 && l2 == 32 && memcmp(s1, s2, 32) == 0);
    psa_destroy_key(o1);
    psa_destroy_key(o2);
    psa_destroy_key(gen);
  }
  DONE();
}
