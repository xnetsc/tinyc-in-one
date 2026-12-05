/* Known-answer tests for the aarch64 crypto extension NEON
   intrinsics.  AES is checked against the FIPS-197 AES-128
   vectors (encryption and decryption; the round, last-round,
   mix-columns and inverse-mix-columns instructions all take
   part), SHA-1 and SHA-256 against the FIPS 180-4 "abc"
   digests computed through the SHA instructions (the SHA-256
   message schedule runs through SHA256SU0/SHA256SU1, the
   SHA-1 schedule is plain C).  Built and run by
   run_crypto_tests.sh with both this compiler and gcc. */
#include <arm_neon.h>
#include <stdio.h>
#include <string.h>

static int fails;

static void check128(const char *what, uint8x16_t got,
                     const unsigned char want[16])
{
    unsigned char buf[16];
    vst1q_u8(buf, got);
    if (memcmp(buf, want, 16)) {
        int i;
        printf("FAIL %s: got ", what);
        for (i = 0; i < 16; i++)
            printf("%02x", buf[i]);
        printf("\n");
        fails++;
    }
}

static void check_digest(const char *what, const unsigned *got,
                         int n, const char *want_hex)
{
    char buf[129];
    int i;
    for (i = 0; i < n; i++)
        sprintf(buf + 8 * i, "%08x", got[i]);
    if (strcmp(buf, want_hex)) {
        printf("FAIL %s: got %s want %s\n", what, buf, want_hex);
        fails++;
    }
}

/* ------------------------------------------------------------------ */
/* AES                                                                 */
/* ------------------------------------------------------------------ */

/* the S-box, computed from its definition (multiplicative
   inverse in GF(2^8) followed by the affine map); used only by
   the scalar key expansion */
static unsigned char sbox[256];

static unsigned char gf_mul(unsigned char a, unsigned char b)
{
    unsigned char r = 0;
    while (b) {
        if (b & 1)
            r ^= a;
        a = (unsigned char)((a << 1) ^ ((a & 0x80) ? 0x1b : 0));
        b >>= 1;
    }
    return r;
}

static void init_sbox(void)
{
    int x, i;
    for (x = 0; x < 256; x++) {
        unsigned char inv = 0, s, c;
        if (x) {
            unsigned char base = (unsigned char)x, acc = 1;
            int e = 254;
            while (e) {
                if (e & 1)
                    acc = gf_mul(acc, base);
                base = gf_mul(base, base);
                e >>= 1;
            }
            inv = acc;
        }
        s = inv;
        c = inv;
        for (i = 0; i < 4; i++) {
            c = (unsigned char)((c << 1) | (c >> 7));
            s ^= c;
        }
        sbox[x] = (unsigned char)(s ^ 0x63);
    }
}

static void expand128(const unsigned char *key, uint8x16_t rk[11])
{
    static const unsigned char rcon[10] = {
        0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36
    };
    unsigned char w[176];
    int i;
    memcpy(w, key, 16);
    for (i = 4; i < 44; i++) {
        unsigned char t[4];
        memcpy(t, w + 4 * (i - 1), 4);
        if (i % 4 == 0) {
            unsigned char u[4];
            u[0] = (unsigned char)(sbox[t[1]] ^ rcon[i / 4 - 1]);
            u[1] = sbox[t[2]];
            u[2] = sbox[t[3]];
            u[3] = sbox[t[0]];
            memcpy(t, u, 4);
        }
        w[4 * i + 0] = (unsigned char)(w[4 * (i - 4) + 0] ^ t[0]);
        w[4 * i + 1] = (unsigned char)(w[4 * (i - 4) + 1] ^ t[1]);
        w[4 * i + 2] = (unsigned char)(w[4 * (i - 4) + 2] ^ t[2]);
        w[4 * i + 3] = (unsigned char)(w[4 * (i - 4) + 3] ^ t[3]);
    }
    for (i = 0; i < 11; i++)
        rk[i] = vld1q_u8(w + 16 * i);
}

static uint8x16_t aes_encrypt(uint8x16_t s, const uint8x16_t *rk)
{
    int i;
    for (i = 0; i < 9; i++)
        s = vaesmcq_u8(vaeseq_u8(s, rk[i]));
    return veorq_u8(vaeseq_u8(s, rk[9]), rk[10]);
}

static uint8x16_t aes_decrypt(uint8x16_t s, const uint8x16_t *rk)
{
    /* the equivalent inverse cipher (FIPS-197 5.3.5): each
       round is InvSubBytes/InvShiftRows, InvMixColumns, then
       AddRoundKey with the InvMixColumns-transformed round
       key, which is what AESIMC produces */
    uint8x16_t zero = vdupq_n_u8(0);
    int i;
    s = vaesdq_u8(s, rk[10]);
    for (i = 9; i >= 1; i--) {
        s = vaesimcq_u8(s);
        s = veorq_u8(s, vaesimcq_u8(rk[i]));
        s = vaesdq_u8(s, zero);
    }
    return veorq_u8(s, rk[0]);
}

static void test_aes(void)
{
    /* FIPS-197 appendix B / C.1 */
    static const unsigned char key[16] = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
        0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f
    };
    static const unsigned char pt[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff
    };
    static const unsigned char ct[16] = {
        0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
        0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a
    };
    /* FIPS-197 appendix A.1 first and last round keys */
    static const unsigned char key_a1[16] = {
        0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
        0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c
    };
    static const unsigned char rk1_a1[16] = {
        0xa0, 0xfa, 0xfe, 0x17, 0x88, 0x54, 0x2c, 0xb1,
        0x23, 0xa3, 0x39, 0x39, 0x2a, 0x6c, 0x76, 0x05
    };
    static const unsigned char rk10_a1[16] = {
        0xd0, 0x14, 0xf9, 0xa8, 0xc9, 0xee, 0x25, 0x89,
        0xe1, 0x3f, 0x0c, 0xc8, 0xb6, 0x63, 0x0c, 0xa6
    };
    uint8x16_t rk[11];
    expand128(key, rk);
    check128("aes128 encrypt", aes_encrypt(vld1q_u8(pt), rk), ct);
    check128("aes128 decrypt", aes_decrypt(vld1q_u8(ct), rk), pt);
    expand128(key_a1, rk);
    check128("aes key expansion rk1", rk[1], rk1_a1);
    check128("aes key expansion rk10", rk[10], rk10_a1);
}

/* ------------------------------------------------------------------ */
/* SHA-256                                                             */
/* ------------------------------------------------------------------ */

static const unsigned sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static void test_sha256(void)
{
    /* the padded "abc" block, as big-endian words in four
       message vectors */
    unsigned mw_[4][4] = {
        { 0x61626380u, 0, 0, 0 },
        { 0, 0, 0, 0 },
        { 0, 0, 0, 0 },
        { 0, 0, 0, 24 }
    };
    unsigned h[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    /* the state vectors hold (a,b,c,d) and (e,f,g,h) in
       lanes 0..3 */
    uint32x4_t abcd = vld1q_u32(h);
    uint32x4_t efgh = vld1q_u32(h + 4);
    uint32x4_t m[4];
    int g;
    for (g = 0; g < 4; g++)
        m[g] = vld1q_u32(mw_[g]);
    for (g = 0; g < 16; g++) {
        int c = g % 4;
        uint32x4_t wk = vaddq_u32(m[c],
                                  vld1q_u32(sha256_k + 4 * g));
        uint32x4_t t;
        if (g == 0) {
            m[0] = vsha256su0q_u32(m[0], m[1]);
        } else if (g <= 12) {
            /* SU0 starts the group after next in the current
               register; SU1 completes the register whose turn
               comes three groups later (its accumulator is the
               SU0 output from three groups ago) */
            m[c] = vsha256su0q_u32(m[c], m[(c + 1) % 4]);
            m[(c + 3) % 4] = vsha256su1q_u32(m[(c + 3) % 4],
                                             m[(c + 1) % 4],
                                             m[(c + 2) % 4]);
        }
        /* SHA256H updates abcd; SHA256H2 then updates efgh
           reading the abcd value from the start of the group */
        t = vsha256hq_u32(abcd, efgh, wk);
        efgh = vsha256h2q_u32(efgh, abcd, wk);
        abcd = t;
    }
    {
        unsigned ab_[4], ef_[4];
        vst1q_u32(ab_, abcd);
        vst1q_u32(ef_, efgh);
        h[0] += ab_[0]; h[1] += ab_[1]; h[2] += ab_[2]; h[3] += ab_[3];
        h[4] += ef_[0]; h[5] += ef_[1]; h[6] += ef_[2]; h[7] += ef_[3];
    }
    check_digest("sha256(abc)", h, 8,
                 "ba7816bf8f01cfea414140de5dae2223"
                 "b00361a396177a9cb410ff61f20015ad");
}

/* ------------------------------------------------------------------ */
/* SHA-1                                                               */
/* ------------------------------------------------------------------ */

static unsigned rol32(unsigned x, int n)
{
    return (x << n) | (x >> (32 - n));
}

static void test_sha1(void)
{
    static const unsigned kseg[4] = {
        0x5a827999u, 0x6ed9eba1u, 0x8f1bbcdcu, 0xca62c1d6u
    };
    unsigned w[80];
    unsigned h[5] = {
        0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u
    };
    uint32x4_t abcd;
    unsigned e, en;
    int t, g, j;
    w[0] = 0x61626380u;
    for (t = 1; t < 15; t++)
        w[t] = 0;
    w[15] = 24;
    for (t = 16; t < 80; t++)
        w[t] = rol32(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);
    abcd = vld1q_u32(h);
    e = h[4];
    for (g = 0; g < 20; g++) {
        unsigned kw_[4];
        uint32x4_t wk;
        for (j = 0; j < 4; j++)
            kw_[j] = w[4 * g + j] + kseg[g / 5];
        wk = vld1q_u32(kw_);
        /* the E for the next group is SHA1H of the A at the
           start of this group (lane 0 of the state vector) */
        en = vsha1h_u32(vgetq_lane_u32(abcd, 0));
        if (g < 5)
            abcd = vsha1cq_u32(abcd, e, wk);
        else if (g < 10)
            abcd = vsha1pq_u32(abcd, e, wk);
        else if (g < 15)
            abcd = vsha1mq_u32(abcd, e, wk);
        else
            abcd = vsha1pq_u32(abcd, e, wk);
        e = en;
    }
    {
        unsigned out[4];
        vst1q_u32(out, abcd);
        h[0] += out[0]; h[1] += out[1]; h[2] += out[2]; h[3] += out[3];
    }
    h[4] += e;
    check_digest("sha1(abc)", h, 5,
                 "a9993e364706816aba3e25717850c26c9cd0d89d");
}

int main(void)
{
    init_sbox();
    test_aes();
    test_sha256();
    test_sha1();
    if (fails) {
        printf("neon crypto KAT: %d FAILURES\n", fails);
        return 1;
    }
    printf("neon crypto KAT: all passed\n");
    return 0;
}
