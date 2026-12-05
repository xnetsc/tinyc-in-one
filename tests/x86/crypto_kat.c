/* Known-answer tests for the AES-NI / PCLMULQDQ / SHA-NI
   intrinsics.  AES is checked against the FIPS-197 vectors
   (encryption, decryption, the last-round forms and the
   inverse-mix-columns round keys all go through the
   instructions), PCLMULQDQ against fixed carry-less products,
   and SHA-1 / SHA-256 against the FIPS 180-4 "abc" digests
   computed through the SHA extensions.  Built and run by
   run_crypto_tests.sh with both this compiler and gcc. */
#include <immintrin.h>
#include <stdio.h>
#include <string.h>

static int fails;

static void check128(const char *what, __m128i got,
                     const unsigned char want[16])
{
    unsigned char buf[16];
    _mm_storeu_si128((__m128i *)buf, got);
    if (memcmp(buf, want, 16)) {
        printf("FAIL %s: got ", what);
        for (int i = 0; i < 16; i++)
            printf("%02x", buf[i]);
        printf("\n");
        fails++;
    }
}

static void check_digest(const char *what, const unsigned *got,
                           int n, const char *want_hex)
{
    char buf[129];
    for (int i = 0; i < n; i++)
        sprintf(buf + 8 * i, "%08x", got[i]);
    if (strcmp(buf, want_hex)) {
        printf("FAIL %s: got %s want %s\n", what, buf, want_hex);
        fails++;
    }
}

static __m128i load128(const unsigned char *p)
{
    return _mm_loadu_si128((const __m128i *)p);
}

/* ------------------------------------------------------------------ */
/* AES                                                                 */
/* ------------------------------------------------------------------ */

/* one AES-128 round-key step from the AESKEYGENASSIST output */
static __m128i expand_step(__m128i k, __m128i assist)
{
    assist = _mm_shuffle_epi32(assist, 0xff);
    k = _mm_xor_si128(k, _mm_slli_si128(k, 4));
    k = _mm_xor_si128(k, _mm_slli_si128(k, 4));
    k = _mm_xor_si128(k, _mm_slli_si128(k, 4));
    return _mm_xor_si128(k, assist);
}

static void expand128(const unsigned char *key, __m128i rk[11])
{
    rk[0] = load128(key);
#define STEP(i, rc) \
    rk[i] = expand_step(rk[i - 1], \
                        _mm_aeskeygenassist_si128(rk[i - 1], rc))
    STEP(1, 0x01);
    STEP(2, 0x02);
    STEP(3, 0x04);
    STEP(4, 0x08);
    STEP(5, 0x10);
    STEP(6, 0x20);
    STEP(7, 0x40);
    STEP(8, 0x80);
    STEP(9, 0x1b);
    STEP(10, 0x36);
#undef STEP
}

static __m128i aes_encrypt(__m128i s, const __m128i *rk, int rounds)
{
    s = _mm_xor_si128(s, rk[0]);
    for (int i = 1; i < rounds; i++)
        s = _mm_aesenc_si128(s, rk[i]);
    return _mm_aesenclast_si128(s, rk[rounds]);
}

static __m128i aes_decrypt(__m128i s, const __m128i *rk, int rounds)
{
    s = _mm_xor_si128(s, rk[rounds]);
    for (int i = rounds - 1; i >= 1; i--)
        s = _mm_aesdec_si128(s, _mm_aesimc_si128(rk[i]));
    return _mm_aesdeclast_si128(s, rk[0]);
}

/* S-box computed from its definition (GF inverse + affine
   transform); only used to expand the 192/256-bit keys, the
   rounds themselves always go through the instructions. */
static unsigned char sbox[256];
static unsigned gf_mul(unsigned a, unsigned b)
{
    unsigned p = 0;
    for (int j = 0; j < 8; j++) {
        if (b & 1)
            p ^= a;
        a = (a << 1) ^ ((a & 0x80) ? 0x11b : 0);
        b >>= 1;
    }
    return p & 0xff;
}

static void build_sbox(void)
{
    for (int x = 0; x < 256; x++) {
        unsigned inv = 0;
        if (x) { /* inv = x^254 in GF(2^8) */
            unsigned r = 1, base = (unsigned)x;
            for (int e = 254; e; e >>= 1) {
                if (e & 1)
                    r = gf_mul(r, base);
                base = gf_mul(base, base);
            }
            inv = r;
        }
        unsigned s = inv ^ ((inv << 1) | (inv >> 7)) ^
            ((inv << 2) | (inv >> 6)) ^ ((inv << 3) | (inv >> 5)) ^
            ((inv << 4) | (inv >> 4)) ^ 0x63;
        sbox[x] = (unsigned char)(s & 0xff);
    }
}

static void expand_generic(const unsigned char *key, int nk,
                           unsigned char *rk_bytes)
{
    int nr = nk + 6, total = 4 * (nr + 1);
    memcpy(rk_bytes, key, 4 * nk);
    unsigned char rcon = 1;
    for (int i = nk; i < total; i++) {
        unsigned char t[4];
        memcpy(t, rk_bytes + 4 * (i - 1), 4);
        if (i % nk == 0) {
            unsigned char u = t[0];
            t[0] = (unsigned char)(sbox[t[1]] ^ rcon);
            t[1] = sbox[t[2]];
            t[2] = sbox[t[3]];
            t[3] = sbox[u];
            rcon = (unsigned char)((rcon << 1) ^
                                    ((rcon & 0x80) ? 0x1b : 0));
        } else if (nk > 6 && i % nk == 4) {
            for (int j = 0; j < 4; j++)
                t[j] = sbox[t[j]];
        }
        for (int j = 0; j < 4; j++)
            rk_bytes[4 * i + j] =
                (unsigned char)(rk_bytes[4 * (i - nk) + j] ^ t[j]);
    }
}

static const unsigned char fips_key[32] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
    0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f
};
static const unsigned char fips_pt[16] = {
    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
    0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff
};
static const unsigned char fips_ct128[16] = {
    0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
    0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a
};
static const unsigned char fips_ct192[16] = {
    0xdd, 0xa9, 0x7c, 0xa4, 0x86, 0x4c, 0xdf, 0xe0,
    0x6e, 0xaf, 0x70, 0xa0, 0xec, 0x0d, 0x71, 0x91
};
static const unsigned char fips_ct256[16] = {
    0x8e, 0xa2, 0xb7, 0xca, 0x51, 0x67, 0x45, 0xbf,
    0xea, 0xfc, 0x49, 0x90, 0x4b, 0x49, 0x60, 0x89
};

static void test_aes(void)
{
    /* AES-128 with the AESKEYGENASSIST expansion; the round
       keys themselves are FIPS-197 Appendix A.1 values for the
       A.1 key */
    static const unsigned char a1_key[16] = {
        0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
        0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c
    };
    static const unsigned char a1_rk1[16] = {
        0xa0, 0xfa, 0xfe, 0x17, 0x88, 0x54, 0x2c, 0xb1,
        0x23, 0xa3, 0x39, 0x39, 0x2a, 0x6c, 0x76, 0x05
    };
    static const unsigned char a1_rk10[16] = {
        0xd0, 0x14, 0xf9, 0xa8, 0xc9, 0xee, 0x25, 0x89,
        0xe1, 0x3f, 0x0c, 0xc8, 0xb6, 0x63, 0x0c, 0xa6
    };
    __m128i rk[15];
    expand128(a1_key, rk);
    check128("aes128 A.1 round key 1", rk[1], a1_rk1);
    check128("aes128 A.1 round key 10", rk[10], a1_rk10);

    expand128(fips_key, rk);
    __m128i ct = aes_encrypt(load128(fips_pt), rk, 10);
    check128("aes128 encrypt", ct, fips_ct128);
    check128("aes128 decrypt", aes_decrypt(ct, rk, 10), fips_pt);

    /* 192 / 256 through the generic expansion */
    build_sbox();
    unsigned char rkb[240];
    __m128i rk2[15];

    expand_generic(fips_key, 6, rkb);
    for (int i = 0; i < 13; i++)
        rk2[i] = load128(rkb + 16 * i);
    ct = aes_encrypt(load128(fips_pt), rk2, 12);
    check128("aes192 encrypt", ct, fips_ct192);
    check128("aes192 decrypt", aes_decrypt(ct, rk2, 12), fips_pt);

    expand_generic(fips_key, 8, rkb);
    for (int i = 0; i < 15; i++)
        rk2[i] = load128(rkb + 16 * i);
    ct = aes_encrypt(load128(fips_pt), rk2, 14);
    check128("aes256 encrypt", ct, fips_ct256);
    check128("aes256 decrypt", aes_decrypt(ct, rk2, 14), fips_pt);
}

/* ------------------------------------------------------------------ */
/* PCLMULQDQ                                                           */
/* ------------------------------------------------------------------ */

static void test_pclmul(void)
{
    /* a = (hi fedcba9876543210, lo 0123456789abcdef),
       b = (hi 0706050403020100, lo 0f0e0d0c0b0a0908);
       imm bit 0 selects the half of a, imm bit 4 the half
       of b */
    static const unsigned long long want[4][2] = {
        { 0x022eff0c055af878ULL, 0x000efd2c077afa58ULL }, /* imm 00 */
        { 0x072b040803a30080ULL, 0x050b0628018302a0ULL }, /* imm 01 */
        { 0x0227ec340113ef00ULL, 0x0007ee140333ed20ULL }, /* imm 10 */
        { 0x00da10c800121000ULL, 0x02fa12e802321220ULL }  /* imm 11 */
    };
    static const int imms[4] = { 0x00, 0x01, 0x10, 0x11 };
    __m128i a = _mm_set_epi64x((long long)0xfedcba9876543210ULL,
                               (long long)0x0123456789abcdefULL);
    __m128i b = _mm_set_epi64x((long long)0x0706050403020100ULL,
                               (long long)0x0f0e0d0c0b0a0908ULL);
    for (int i = 0; i < 4; i++) {
        __m128i r;
        unsigned long long got[2];
        switch (imms[i]) {
        case 0x00: r = _mm_clmulepi64_si128(a, b, 0x00); break;
        case 0x01: r = _mm_clmulepi64_si128(a, b, 0x01); break;
        case 0x10: r = _mm_clmulepi64_si128(a, b, 0x10); break;
        default:   r = _mm_clmulepi64_si128(a, b, 0x11); break;
        }
        _mm_storeu_si128((__m128i *)got, r);
        if (got[0] != want[i][0] || got[1] != want[i][1]) {
            printf("FAIL pclmul imm %02x: got %016llx %016llx\n",
                   imms[i], got[0], got[1]);
            fails++;
        }
    }
}

/* ------------------------------------------------------------------ */
/* SHA-256                                                             */
/* ------------------------------------------------------------------ */

static const unsigned sha256_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
    0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
    0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
    0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

static void test_sha256(void)
{
    unsigned h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                      0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    unsigned char blk[64] = "abc";
    blk[3] = 0x80;
    blk[63] = 24;
    const __m128i flip = _mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11,
                                      4, 5, 6, 7, 0, 1, 2, 3);
    __m128i w[16];
    for (int g = 0; g < 4; g++)
        w[g] = _mm_shuffle_epi8(load128(blk + 16 * g), flip);
    for (int g = 4; g < 16; g++) {
        __m128i t = _mm_sha256msg1_epu32(w[g - 4], w[g - 3]);
        t = _mm_add_epi32(t, _mm_alignr_epi8(w[g - 1], w[g - 2], 4));
        w[g] = _mm_sha256msg2_epu32(t, w[g - 1]);
    }
    /* the state lives in two registers in the (A,B,E,F) /
       (C,D,G,H) lane arrangement the RNDS2 instruction uses */
    __m128i x1 = _mm_loadu_si128((const __m128i *)h);
    __m128i x2 = _mm_loadu_si128((const __m128i *)(h + 4));
    x1 = _mm_shuffle_epi32(x1, 0xb1);
    x2 = _mm_shuffle_epi32(x2, 0x1b);
    __m128i x7 = x1;
    x1 = _mm_alignr_epi8(x1, x2, 8);
    x2 = _mm_blend_epi16(x2, x7, 0xf0);
    __m128i s1 = x1, s2 = x2;
    for (int g = 0; g < 16; g++) {
        __m128i kw = _mm_add_epi32(w[g],
                                   _mm_loadu_si128(
                                       (const __m128i *)(sha256_k + 4 * g)));
        x2 = _mm_sha256rnds2_epu32(x2, x1, kw);
        kw = _mm_shuffle_epi32(kw, 0x0e);
        x1 = _mm_sha256rnds2_epu32(x1, x2, kw);
    }
    x1 = _mm_add_epi32(x1, s1);
    x2 = _mm_add_epi32(x2, s2);
    x1 = _mm_shuffle_epi32(x1, 0x1b);
    x2 = _mm_shuffle_epi32(x2, 0xb1);
    x7 = x1;
    x1 = _mm_blend_epi16(x1, x2, 0xf0);
    x2 = _mm_alignr_epi8(x2, x7, 8);
    _mm_storeu_si128((__m128i *)h, x1);
    _mm_storeu_si128((__m128i *)(h + 4), x2);
    check_digest("sha256(abc)", h, 8,
                 "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410"
                 "ff61f20015ad");
}

/* ------------------------------------------------------------------ */
/* SHA-1                                                               */
/* ------------------------------------------------------------------ */

static void test_sha1(void)
{
    unsigned h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe,
                      0x10325476, 0xc3d2e1f0 };
    unsigned char blk[64] = "abc";
    blk[3] = 0x80;
    blk[63] = 24;
    /* the SHA-1 message vectors are fully byte-reversed, so
       lane 3 holds the group's first word (the order RNDS4
       consumes the words in) */
    const __m128i flip = _mm_set_epi8(0, 1, 2, 3, 4, 5, 6, 7,
                                      8, 9, 10, 11, 12, 13, 14, 15);
    __m128i w[20];
    for (int g = 0; g < 4; g++)
        w[g] = _mm_shuffle_epi8(load128(blk + 16 * g), flip);
    for (int g = 4; g < 20; g++) {
        __m128i t = _mm_xor_si128(_mm_sha1msg1_epu32(w[g - 4], w[g - 3]),
                                  w[g - 2]);
        w[g] = _mm_sha1msg2_epu32(t, w[g - 1]);
    }
    /* ABCD in one register (A in the top lane), E alone in the
       top lane of its own; the two E carriers alternate, each
       holding the ABCD copy the next NEXTE is computed from */
    __m128i abcd = _mm_shuffle_epi32(
        _mm_loadu_si128((const __m128i *)h), 0x1b);
    __m128i e0 = _mm_set_epi32((int)h[4], 0, 0, 0);
    __m128i abcd0 = abcd;
    __m128i c[2];
    c[0] = _mm_add_epi32(e0, w[0]);
    for (int g = 0; g < 20; g++) {
        if (g) {
            c[g % 2] = _mm_sha1nexte_epu32(c[g % 2], w[g]);
            c[(g + 1) % 2] = abcd;
        }
        switch (g / 5) {
        case 0:  abcd = _mm_sha1rnds4_epu32(abcd, c[g % 2], 0); break;
        case 1:  abcd = _mm_sha1rnds4_epu32(abcd, c[g % 2], 1); break;
        case 2:  abcd = _mm_sha1rnds4_epu32(abcd, c[g % 2], 2); break;
        default: abcd = _mm_sha1rnds4_epu32(abcd, c[g % 2], 3); break;
        }
        if (g == 0)
            c[1] = abcd0;
    }
    /* after the last group the saved carrier holds the ABCD the
       final E is derived from; the digest E is its NEXTE over
       the initial E */
    __m128i ef = _mm_sha1nexte_epu32(c[0], e0);
    abcd = _mm_add_epi32(abcd, abcd0);
    abcd = _mm_shuffle_epi32(abcd, 0x1b);
    _mm_storeu_si128((__m128i *)h, abcd);
    h[4] = (unsigned)_mm_extract_epi32(ef, 3);
    check_digest("sha1(abc)", h, 5,
                 "a9993e364706816aba3e25717850c26c9cd0d89d");
}

int main(void)
{
    test_aes();
    test_pclmul();
    test_sha256();
    test_sha1();
    if (fails) {
        printf("crypto KAT: %d failure(s)\n", fails);
        return 1;
    }
    printf("crypto KAT: all ok\n");
    return 0;
}
