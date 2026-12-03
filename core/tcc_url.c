/* tcc_url.c - network URL support for the compiler's add surfaces.
 * See tinyc_url.h for the model. This unit is compiled only into
 * builds that carry the feature (TINYC_HAVE_URL on the libtcc
 * side); it links the project's libcurl statically, with mbedTLS
 * as the TLS backend - the same libraries, from the same vendored
 * sources and family configuration, that the bundled default
 * libraries are built from (tools/build_host_libs.sh builds the
 * host-flavoured archives this unit links against).
 */

#include "tinyc_url.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <errno.h>
#include <time.h>

#ifdef _WIN32
# include <windows.h>
# include <direct.h>
#else
# include <unistd.h>
# include <fcntl.h>
# include <sys/wait.h>
#endif

#include <curl/curl.h>

/* ------------------------------------------------------------------ */
/* small utilities                                                     */

static char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static char *xstrndup(const char *s, size_t n)
{
    char *p = (char *)malloc(n + 1);
    if (p) { memcpy(p, s, n); p[n] = 0; }
    return p;
}

static int is_sep(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

/* mkdir -p for a directory path (both separators on Windows). */
static int mkdir_p(const char *path)
{
    char buf[4096];
    size_t i, n = strlen(path);
    if (n >= sizeof buf) return -1;
    memcpy(buf, path, n + 1);
    for (i = 1; i <= n; i++) {
        if (is_sep(buf[i]) || buf[i] == 0) {
            char save = buf[i];
            buf[i] = 0;
#ifdef _WIN32
            _mkdir(buf);
#else
            mkdir(buf, 0777);
#endif
            buf[i] = save;
        }
    }
    return 0;
}

static int mkdir_parent(const char *filepath)
{
    char buf[4096];
    size_t n = strlen(filepath);
    const char *slash = NULL;
    size_t i;
    if (n >= sizeof buf) return -1;
    for (i = 0; i < n; i++)
        if (is_sep(filepath[i])) slash = filepath + i;
    if (!slash) return 0;
    memcpy(buf, filepath, slash - filepath);
    buf[slash - filepath] = 0;
    return mkdir_p(buf);
}

static int file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static char g_last_error[1024];

static int set_error(const char *fmt, const char *a1)
{
    if (a1)
        snprintf(g_last_error, sizeof g_last_error, fmt, a1);
    else
        snprintf(g_last_error, sizeof g_last_error, "%s", fmt);
    return TINYC_URL_ERROR;
}

const char *tinyc_url_last_error(void)
{
    return g_last_error;
}

int tinyc_url_is_url(const char *s)
{
    return s && (strncmp(s, "http://", 7) == 0 ||
                 strncmp(s, "https://", 8) == 0);
}

char *tinyc_url_join(const char *dir_url, const char *name)
{
    size_t dl = strlen(dir_url), nl = strlen(name);
    int slash = dl > 0 && dir_url[dl - 1] != '/';
    char *out = (char *)malloc(dl + slash + nl + 1);
    if (!out) return NULL;
    memcpy(out, dir_url, dl);
    if (slash) out[dl++] = '/';
    memcpy(out + dl, name, nl + 1);
    return out;
}

void tinyc_url_free(void *p)
{
    free(p);
}

/* ------------------------------------------------------------------ */
/* SHA-256 (cache keys)                                                */

typedef struct {
    uint32_t h[8];
    uint64_t len;
    unsigned char block[64];
    size_t used;
} Sha256;

static const uint32_t SHA_K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,
    0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
    0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,
    0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,
    0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
    0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,
    0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,
    0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
    0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(Sha256 *c, const unsigned char *p)
{
    uint32_t w[64];
    uint32_t a, b, cc, d, e, f, g, h;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
               ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = ROR32(w[i - 15], 7) ^ ROR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR32(w[i - 2], 17) ^ ROR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3];
    e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];
    for (i = 0; i < 64; i++) {
        uint32_t S1 = ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + S1 + ch + SHA_K[i] + w[i];
        uint32_t S0 = ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22);
        uint32_t mj = (a & b) ^ (a & cc) ^ (b & cc);
        uint32_t t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1;
        d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d;
    c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}

static void sha256_init(Sha256 *c)
{
    static const uint32_t H0[8] = {
        0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
        0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
    };
    memcpy(c->h, H0, sizeof H0);
    c->len = 0;
    c->used = 0;
}

static void sha256_update(Sha256 *c, const unsigned char *p, size_t n)
{
    c->len += n;
    while (n) {
        size_t take = 64 - c->used;
        if (take > n) take = n;
        memcpy(c->block + c->used, p, take);
        c->used += take;
        p += take;
        n -= take;
        if (c->used == 64) {
            sha256_block(c, c->block);
            c->used = 0;
        }
    }
}

static void sha256_final(Sha256 *c, unsigned char out[32])
{
    uint64_t bits = c->len * 8;
    unsigned char pad = 0x80;
    unsigned char zero = 0;
    unsigned char lb[8];
    int i;
    sha256_update(c, &pad, 1);
    while (c->used != 56)
        sha256_update(c, &zero, 1);
    for (i = 0; i < 8; i++)
        lb[i] = (unsigned char)(bits >> (56 - 8 * i));
    /* feed the length directly: it must not count into c->len */
    memcpy(c->block + c->used, lb, 8);
    sha256_block(c, c->block);
    for (i = 0; i < 8; i++) {
        out[i * 4] = (unsigned char)(c->h[i] >> 24);
        out[i * 4 + 1] = (unsigned char)(c->h[i] >> 16);
        out[i * 4 + 2] = (unsigned char)(c->h[i] >> 8);
        out[i * 4 + 3] = (unsigned char)(c->h[i]);
    }
}

static char *sha256_hex(const unsigned char digest[32])
{
    static const char hexd[] = "0123456789abcdef";
    char *out = (char *)malloc(65);
    int i;
    if (!out) return NULL;
    for (i = 0; i < 32; i++) {
        out[i * 2] = hexd[digest[i] >> 4];
        out[i * 2 + 1] = hexd[digest[i] & 15];
    }
    out[64] = 0;
    return out;
}

char *tinyc_url_hash_str(const char *s)
{
    Sha256 c;
    unsigned char digest[32];
    sha256_init(&c);
    sha256_update(&c, (const unsigned char *)s, strlen(s));
    sha256_final(&c, digest);
    return sha256_hex(digest);
}

char *tinyc_url_hash_file(const char *path)
{
    Sha256 c;
    unsigned char digest[32];
    unsigned char buf[8192];
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return NULL;
    sha256_init(&c);
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        sha256_update(&c, buf, n);
    fclose(f);
    sha256_final(&c, digest);
    return sha256_hex(digest);
}

/* ------------------------------------------------------------------ */
/* cache root                                                          */

const char *tinyc_url_cache_root(void)
{
    static char root[4096];
    const char *e;
    if (root[0]) return root;
    e = getenv("TINYC_URL_CACHE");
    if (e && *e) {
        snprintf(root, sizeof root, "%s", e);
    } else if ((e = getenv("XDG_CACHE_HOME")) && *e) {
        snprintf(root, sizeof root, "%s/tinyc/url", e);
    } else if ((e = getenv("HOME")) && *e) {
        snprintf(root, sizeof root, "%s/.cache/tinyc/url", e);
#ifdef _WIN32
    } else if ((e = getenv("LOCALAPPDATA")) && *e) {
        snprintf(root, sizeof root, "%s/tinyc/url", e);
    } else if ((e = getenv("TEMP")) && *e) {
        snprintf(root, sizeof root, "%s/tinyc-url-cache", e);
#endif
    } else if ((e = getenv("TMPDIR")) && *e) {
        snprintf(root, sizeof root, "%s/tinyc-url-cache", e);
    } else {
        snprintf(root, sizeof root, "/tmp/tinyc-url-cache");
    }
    mkdir_p(root);
    return root;
}

/* ------------------------------------------------------------------ */
/* fetching (libcurl; mbedTLS is its TLS backend by configuration)     */

struct fetch_sink {
    FILE *out;
    int io_error;
};

static size_t fetch_write(void *ptr, size_t size, size_t nmemb, void *ud)
{
    struct fetch_sink *sink = (struct fetch_sink *)ud;
    size_t n = fwrite(ptr, size, nmemb, sink->out);
    if (n != nmemb) sink->io_error = 1;
    return n;
}

static int g_curl_ready;

static int fetch_perform(const char *url, const char *dest)
{
    CURL *curl;
    CURLcode rc;
    long code = 0;
    char tmpl[4400];
    struct fetch_sink sink;

    if (!g_curl_ready) {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
            return set_error("failed to initialise the HTTP client", NULL);
        g_curl_ready = 1;
    }
    if (mkdir_parent(dest) != 0)
        return set_error("cannot create the cache directory for '%s'", dest);
    snprintf(tmpl, sizeof tmpl, "%s.part-%ld", dest, (long)
#ifndef _WIN32
             getpid()
#else
             GetCurrentProcessId()
#endif
             );
    sink.out = fopen(tmpl, "wb");
    if (!sink.out)
        return set_error("cannot open a temporary file for '%s'", dest);
    sink.io_error = 0;

    curl = curl_easy_init();
    if (!curl) {
        fclose(sink.out);
        remove(tmpl);
        return set_error("failed to initialise the HTTP client", NULL);
    }
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, fetch_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "tinyc");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    /* TLS verification stays on (the default); point the TLS
     * backend at the platform CA bundle when the compiled-in
     * default names none of the standard locations. */
    {
        static const char *ca_paths[] = {
            "/etc/ssl/certs/ca-certificates.crt",
            "/etc/pki/tls/certs/ca-bundle.crt",
            "/etc/ssl/cert.pem",
            NULL
        };
        int i;
        for (i = 0; ca_paths[i]; i++) {
            if (file_exists(ca_paths[i])) {
                curl_easy_setopt(curl, CURLOPT_CAINFO, ca_paths[i]);
                break;
            }
        }
    }
    rc = curl_easy_perform(curl);
    if (rc == CURLE_OK)
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(curl);
    if (fclose(sink.out) != 0) sink.io_error = 1;

    if (rc != CURLE_OK) {
        char msg[1024];
        remove(tmpl);
        snprintf(msg, sizeof msg, "fetching '%s' failed: %s",
                 url, curl_easy_strerror(rc));
        return set_error("%s", msg);
    }
    if (sink.io_error) {
        remove(tmpl);
        return set_error("writing the fetched bytes for '%s' failed", url);
    }
    if (code == 404) {
        remove(tmpl);
        return TINYC_URL_NOT_FOUND;
    }
    if (code < 200 || code >= 300) {
        char msg[1024];
        remove(tmpl);
        snprintf(msg, sizeof msg, "fetching '%s' failed: HTTP %ld", url, code);
        return set_error("%s", msg);
    }
    if (rename(tmpl, dest) != 0) {
        remove(tmpl);
        return set_error("cannot store the fetched bytes at '%s'", dest);
    }
    return TINYC_URL_OK;
}

int tinyc_url_fetch_to(const char *url, const char *dest)
{
    if (!tinyc_url_is_url(url))
        return set_error("'%s' is not an http(s) URL", url);
    return fetch_perform(url, dest);
}

/* the context implementation sits further down; fetched paths are
 * tracked there so they stay valid for the context's lifetime */
static void ctx_track_fetched(TinycUrlCtx *ctx, char *path);

const char *tinyc_url_fetch_file(TinycUrlCtx *ctx, const char *url)
{
    char *hash, *dest;
    const char *base, *slash;
    size_t n;
    hash = tinyc_url_hash_str(url);
    if (!hash) return NULL;
    base = url;
    slash = strrchr(url, '/');
    if (slash && slash[1]) base = slash + 1;
    n = strlen(tinyc_url_cache_root()) + strlen(hash) + strlen(base) + 16;
    dest = (char *)malloc(n);
    if (!dest) { free(hash); return NULL; }
    snprintf(dest, n, "%s/f/%s/%s", tinyc_url_cache_root(), hash, base);
    free(hash);
    if (!file_exists(dest) && fetch_perform(url, dest) != TINYC_URL_OK) {
        free(dest);
        return NULL;
    }
    /* the path stays valid for the context's lifetime */
    if (ctx) ctx_track_fetched(ctx, dest);
    return dest;
}

/* ------------------------------------------------------------------ */
/* inflate (raw deflate, RFC 1951)                                     */

typedef struct {
    const unsigned char *next;
    size_t left;
    unsigned bitbuf;
    int bitcnt;
} BitReader;

static int bits(BitReader *b, int need)
{
    unsigned val = b->bitbuf;
    while (b->bitcnt < need) {
        if (b->left == 0) return -1;
        val |= (unsigned)(*b->next++) << b->bitcnt;
        b->left--;
        b->bitcnt += 8;
    }
    b->bitbuf = val >> need;
    b->bitcnt -= need;
    return (int)(val & ((1u << need) - 1));
}

typedef struct {
    unsigned short counts[16];
    unsigned short symbols[288];
} Huffman;

static int huffman_build(Huffman *h, const unsigned char *lengths, int n)
{
    int i, len, left;
    unsigned short offs[16];
    for (i = 0; i < 16; i++) h->counts[i] = 0;
    for (i = 0; i < n; i++) {
        if (lengths[i] > 15) return -1;
        h->counts[lengths[i]]++;
    }
    if (h->counts[0] == n) return 0; /* no codes at all */
    /* over-subscribed sets are invalid; incomplete sets are left
     * to fail at decode time if actually used */
    left = 1;
    for (len = 1; len < 16; len++) {
        left <<= 1;
        left -= h->counts[len];
        if (left < 0) return -1;
    }
    /* symbols in canonical order: by length, then by symbol */
    offs[1] = 0;
    for (len = 1; len < 15; len++)
        offs[len + 1] = (unsigned short)(offs[len] + h->counts[len]);
    for (i = 0; i < n; i++)
        if (lengths[i])
            h->symbols[offs[lengths[i]]++] = (unsigned short)i;
    return 0;
}

static int huffman_decode(BitReader *b, const Huffman *h)
{
    int len, code = 0, first = 0, index = 0;
    for (len = 1; len < 16; len++) {
        int bit = bits(b, 1);
        int count;
        if (bit < 0) return -1;
        code |= bit;
        count = h->counts[len];
        if (code - count < first)
            return h->symbols[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

static const unsigned short LENGTH_BASE[] = {
    3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,
    115,131,163,195,227,258
};
static const unsigned char LENGTH_EXTRA[] = {
    0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
};
static const unsigned short DIST_BASE[] = {
    1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,
    1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
};
static const unsigned char DIST_EXTRA[] = {
    0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
};

static int inflate_block(BitReader *b, const Huffman *lit, const Huffman *dist,
                         unsigned char *out, size_t out_cap, size_t *out_len)
{
    for (;;) {
        int sym = huffman_decode(b, lit);
        if (sym < 0) return -1;
        if (sym < 256) {
            if (*out_len >= out_cap) return -1;
            out[(*out_len)++] = (unsigned char)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            int li = sym - 257;
            int len, dsym, d;
            if (li >= 29) return -1;
            len = LENGTH_BASE[li];
            if (LENGTH_EXTRA[li]) {
                int extra = bits(b, LENGTH_EXTRA[li]);
                if (extra < 0) return -1;
                len += extra;
            }
            dsym = huffman_decode(b, dist);
            if (dsym < 0 || dsym >= 30) return -1;
            d = DIST_BASE[dsym];
            if (DIST_EXTRA[dsym]) {
                int extra = bits(b, DIST_EXTRA[dsym]);
                if (extra < 0) return -1;
                d += extra;
            }
            if ((size_t)d > *out_len) return -1;
            if (*out_len + (size_t)len > out_cap) return -1;
            while (len-- > 0) {
                out[*out_len] = out[*out_len - d];
                (*out_len)++;
            }
        }
    }
}

/* Decompress a raw deflate stream into out (capacity out_cap).
 * Returns 0 and sets *out_len on success, -1 on any format error. */
static int tinyc_inflate(const unsigned char *in, size_t in_len,
                         unsigned char *out, size_t out_cap, size_t *out_len)
{
    BitReader b;
    b.next = in; b.left = in_len; b.bitbuf = 0; b.bitcnt = 0;
    *out_len = 0;
    for (;;) {
        int last = bits(&b, 1);
        int type = bits(&b, 2);
        if (last < 0 || type < 0) return -1;
        if (type == 0) {
            unsigned len, nlen;
            b.bitbuf = 0; b.bitcnt = 0;
            if (b.left < 4) return -1;
            len = b.next[0] | (b.next[1] << 8);
            nlen = b.next[2] | (b.next[3] << 8);
            if (len != (nlen ^ 0xffff)) return -1;
            b.next += 4; b.left -= 4;
            if (b.left < len || *out_len + len > out_cap) return -1;
            memcpy(out + *out_len, b.next, len);
            *out_len += len;
            b.next += len; b.left -= len;
        } else if (type == 1 || type == 2) {
            Huffman lit, dist;
            unsigned char lengths[288 + 32];
            if (type == 1) {
                int i;
                for (i = 0; i < 144; i++) lengths[i] = 8;
                for (; i < 256; i++) lengths[i] = 9;
                for (; i < 280; i++) lengths[i] = 7;
                for (; i < 288; i++) lengths[i] = 8;
                if (huffman_build(&lit, lengths, 288) != 0) return -1;
                for (i = 0; i < 32; i++) lengths[i] = 5;
                if (huffman_build(&dist, lengths, 32) != 0) return -1;
            } else {
                static const unsigned char ORDER[] = {
                    16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
                };
                int hlit = bits(&b, 5), hdist = bits(&b, 5), hclen = bits(&b, 4);
                Huffman code;
                int i, n;
                if (hlit < 0 || hdist < 0 || hclen < 0) return -1;
                hlit += 257; hdist += 1; hclen += 4;
                if (hlit > 288 || hdist > 32) return -1;
                memset(lengths, 0, sizeof lengths);
                for (i = 0; i < hclen; i++) {
                    int v = bits(&b, 3);
                    if (v < 0) return -1;
                    lengths[ORDER[i]] = (unsigned char)v;
                }
                if (huffman_build(&code, lengths, 19) != 0) return -1;
                n = hlit + hdist;
                i = 0;
                while (i < n) {
                    int sym = huffman_decode(&b, &code);
                    if (sym < 0) return -1;
                    if (sym < 16) {
                        lengths[i++] = (unsigned char)sym;
                    } else if (sym == 16) {
                        int rep, v;
                        if (i == 0) return -1;
                        v = bits(&b, 2);
                        if (v < 0) return -1;
                        rep = 3 + v;
                        if (i + rep > n) return -1;
                        while (rep-- > 0) { lengths[i] = lengths[i - 1]; i++; }
                    } else if (sym == 17) {
                        int rep = bits(&b, 3);
                        if (rep < 0) return -1;
                        rep += 3;
                        if (i + rep > n) return -1;
                        while (rep-- > 0) lengths[i++] = 0;
                    } else {
                        int rep = bits(&b, 7);
                        if (rep < 0) return -1;
                        rep += 11;
                        if (i + rep > n) return -1;
                        while (rep-- > 0) lengths[i++] = 0;
                    }
                }
                if (huffman_build(&lit, lengths, hlit) != 0) return -1;
                if (huffman_build(&dist, lengths + hlit, hdist) != 0) return -1;
            }
            if (inflate_block(&b, &lit, &dist, out, out_cap, out_len) != 0)
                return -1;
        } else {
            return -1;
        }
        if (last) return 0;
    }
}

/* ------------------------------------------------------------------ */
/* zip reading                                                         */

static uint16_t rd16(const unsigned char *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static unsigned char *read_whole_file(const char *path, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    unsigned char *buf;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    buf = (unsigned char *)malloc(n > 0 ? (size_t)n : 1);
    if (!buf) { fclose(f); return NULL; }
    if (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *len_out = (size_t)n;
    return buf;
}

int tinyc_url_is_zip_file(const char *path)
{
    unsigned char sig[4];
    FILE *f = fopen(path, "rb");
    int ok = 0;
    if (!f) return 0;
    if (fread(sig, 1, 4, f) == 4 &&
        sig[0] == 'P' && sig[1] == 'K' && sig[2] == 3 && sig[3] == 4)
        ok = 1;
    fclose(f);
    return ok;
}

/* An entry name is usable when it is relative and no component
 * climbs out of the destination directory. */
static int entry_name_safe(const char *name)
{
    const char *p = name;
    if (p[0] == '/' || p[0] == '\\') return 0;
    while (*p) {
        const char *slash = strchr(p, '/');
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (len == 2 && p[0] == '.' && p[1] == '.') return 0;
        if (len == 1 && p[0] == '.' && !slash) { /* trailing "." ok */ }
        if (!slash) break;
        p = slash + 1;
    }
    return 1;
}

int tinyc_url_unzip(const char *zip_path, const char *dest_dir,
                    char ***names_out)
{
    unsigned char *zip;
    size_t zip_len, i;
    size_t eocd = 0;
    int found = 0;
    int count, idx;
    char **names;
    size_t cd_off, cd_pos;

    *names_out = NULL;
    zip = read_whole_file(zip_path, &zip_len);
    if (!zip)
        return set_error("cannot read '%s'", zip_path);
    if (zip_len < 22) {
        free(zip);
        return set_error("'%s' is not a zip package", zip_path);
    }
    /* locate the End Of Central Directory record */
    {
        size_t start = zip_len - 22;
        size_t min = zip_len > 65557 ? zip_len - 65557 : 0;
        i = start;
        for (;;) {
            if (zip[i] == 'P' && zip[i + 1] == 'K' &&
                zip[i + 2] == 5 && zip[i + 3] == 6) {
                eocd = i;
                found = 1;
                break;
            }
            if (i == min) break;
            i--;
        }
    }
    if (!found) {
        free(zip);
        return set_error("'%s' is not a zip package", zip_path);
    }
    count = rd16(zip + eocd + 10);
    cd_off = rd32(zip + eocd + 16);
    names = (char **)calloc(count > 0 ? count : 1, sizeof(char *));
    if (!names) { free(zip); return set_error("out of memory", NULL); }
    if (mkdir_p(dest_dir) != 0) {
        free(names);
        free(zip);
        return set_error("cannot create '%s'", dest_dir);
    }
    cd_pos = cd_off;
    idx = 0;
    for (i = 0; i < (size_t)count; i++) {
        uint16_t method, nlen, elen, clen;
        uint32_t csize, usize, lhoff;
        const unsigned char *cd;
        char *name;
        size_t lh_len;
        const unsigned char *data;
        unsigned char *content = NULL;
        char dest[4400];

        if (cd_pos + 46 > zip_len || rd32(zip + cd_pos) != 0x02014b50u) {
            set_error("corrupt zip package '%s'", zip_path);
            goto fail;
        }
        cd = zip + cd_pos;
        method = rd16(cd + 10);
        csize = rd32(cd + 20);
        usize = rd32(cd + 24);
        nlen = rd16(cd + 28);
        elen = rd16(cd + 30);
        clen = rd16(cd + 32);
        lhoff = rd32(cd + 42);
        if (cd_pos + 46 + nlen > zip_len) {
            set_error("corrupt zip package '%s'", zip_path);
            goto fail;
        }
        name = xstrndup((const char *)(cd + 46), nlen);
        if (!name) { set_error("out of memory", NULL); goto fail; }
        cd_pos += 46 + nlen + elen + clen;

        if (nlen > 0 && name[nlen - 1] == '/') {
            free(name);
            continue; /* a directory entry: no payload */
        }
        if (!entry_name_safe(name)) {
            set_error("zip entry '%s' is not a safe relative path", name);
            free(name);
            goto fail;
        }
        /* local header: skip to the entry data */
        if ((size_t)lhoff + 30 > zip_len || rd32(zip + lhoff) != 0x04034b50u) {
            set_error("corrupt zip package '%s'", zip_path);
            free(name);
            goto fail;
        }
        lh_len = 30 + rd16(zip + lhoff + 26) + rd16(zip + lhoff + 28);
        if ((size_t)lhoff + lh_len + csize > zip_len) {
            set_error("corrupt zip package '%s'", zip_path);
            free(name);
            goto fail;
        }
        data = zip + lhoff + lh_len;
        if (method == 0) {
            if (csize != usize) {
                set_error("corrupt zip package '%s'", zip_path);
                free(name);
                goto fail;
            }
            content = (unsigned char *)malloc(usize ? usize : 1);
            if (content) memcpy(content, data, usize);
        } else if (method == 8) {
            size_t out_len = 0;
            content = (unsigned char *)malloc(usize ? usize : 1);
            if (content &&
                tinyc_inflate(data, csize, content, usize, &out_len) != 0)
                { free(content); content = NULL; }
            if (content && out_len != usize) { free(content); content = NULL; }
        } else {
            set_error("zip entry '%s' uses an unsupported compression method",
                      name);
            free(name);
            goto fail;
        }
        if (!content) {
            set_error("cannot extract zip entry '%s'", name);
            free(name);
            goto fail;
        }
        snprintf(dest, sizeof dest, "%s/%s", dest_dir, name);
        mkdir_parent(dest);
        {
            FILE *out = fopen(dest, "wb");
            if (!out) {
                set_error("cannot write '%s'", dest);
                free(content);
                free(name);
                goto fail;
            }
            if (usize && fwrite(content, 1, usize, out) != usize) {
                fclose(out);
                set_error("cannot write '%s'", dest);
                free(content);
                free(name);
                goto fail;
            }
            fclose(out);
        }
        free(content);
        names[idx++] = name;
    }
    free(zip);
    *names_out = names;
    return idx;

fail:
    for (i = 0; i < (size_t)idx; i++) free(names[i]);
    free(names);
    free(zip);
    return TINYC_URL_ERROR;
}

void tinyc_url_free_names(char **names, int count)
{
    int i;
    if (!names) return;
    for (i = 0; i < count; i++) free(names[i]);
    free(names);
}

int tinyc_url_read_name_list(const char *path, char ***names_out)
{
    FILE *f = fopen(path, "r");
    char **names = NULL;
    int n = 0;
    char line[1024];
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r'))
            line[--l] = 0;
        if (!l) continue;
        names = (char **)realloc(names, (n + 1) * sizeof(char *));
        names[n++] = xstrdup(line);
    }
    fclose(f);
    *names_out = names;
    return n;
}

int tinyc_url_write_name_list(const char *path, char **names, int count)
{
    FILE *f = fopen(path, "w");
    int i;
    if (!f) return -1;
    for (i = 0; i < count; i++)
        fprintf(f, "%s\n", names[i]);
    fclose(f);
    return 0;
}

/* ------------------------------------------------------------------ */
/* program sniffing (ELF PT_INTERP / PE DLL characteristic)            */

int tinyc_url_file_is_exec(const char *path)
{
    unsigned char hdr[4096];
    FILE *f = fopen(path, "rb");
    size_t n;
    int ret = 0;
    if (!f) return 0;
    n = fread(hdr, 1, sizeof hdr, f);
    fclose(f);
    if (n >= 4 && hdr[0] == 0x7f && hdr[1] == 'E' && hdr[2] == 'L' &&
        hdr[3] == 'F') {
        int is64 = hdr[4] == 2;
        int le = hdr[5] == 1;
        uint64_t phoff;
        unsigned phentsize, phnum, i;
        if (!le || n < 64) return 0;
        if (is64) {
            phoff = rd32(hdr + 32) | ((uint64_t)rd32(hdr + 36) << 32);
            phentsize = rd16(hdr + 54);
            phnum = rd16(hdr + 56);
        } else {
            phoff = rd32(hdr + 28);
            phentsize = rd16(hdr + 42);
            phnum = rd16(hdr + 44);
        }
        /* program headers may live past the sniffed prefix: read
         * them from the file directly. A file is a program when it
         * carries an interpreter (PT_INTERP) and is not a shared
         * library - a DT_SONAME marks a library even when, like
         * glibc's libc, it also carries an interpreter entry. */
        {
            FILE *pf = fopen(path, "rb");
            uint64_t dyn_off = 0;
            int has_interp = 0;
            if (!pf) return 0;
            for (i = 0; i < phnum; i++) {
                unsigned char ph[56];
                uint32_t type;
                if (fseek(pf, (long)(phoff + (uint64_t)i * phentsize),
                          SEEK_SET) != 0 ||
                    fread(ph, 1, is64 ? 56 : 32, pf) != (size_t)(is64 ? 56 : 32))
                    break;
                type = rd32(ph);
                if (type == 3 /* PT_INTERP */) has_interp = 1;
                if (type == 2 /* PT_DYNAMIC */)
                    dyn_off = is64 ? (rd32(ph + 8) | ((uint64_t)rd32(ph + 12) << 32))
                                   : rd32(ph + 4);
            }
            if (has_interp && dyn_off) {
                int is_lib = 0;
                if (fseek(pf, (long)dyn_off, SEEK_SET) == 0) {
                    for (;;) {
                        unsigned char dyn[16];
                        uint64_t tag;
                        if (is64) {
                            if (fread(dyn, 1, 16, pf) != 16) break;
                            tag = rd32(dyn) | ((uint64_t)rd32(dyn + 4) << 32);
                        } else {
                            if (fread(dyn, 1, 8, pf) != 8) break;
                            tag = rd32(dyn);
                        }
                        if (tag == 0) break;       /* DT_NULL */
                        if (tag == 14) {           /* DT_SONAME */
                            is_lib = 1;
                            break;
                        }
                    }
                }
                ret = !is_lib;
            } else {
                ret = has_interp;
            }
            fclose(pf);
        }
        return ret;
    }
    if (n >= 64 && hdr[0] == 'M' && hdr[1] == 'Z') {
        uint32_t peoff = rd32(hdr + 0x3c);
        unsigned char sig[4];
        FILE *pf = fopen(path, "rb");
        if (!pf) return 0;
        if (peoff + 24 <= 65536 &&
            fseek(pf, (long)peoff, SEEK_SET) == 0 &&
            fread(sig, 1, 4, pf) == 4 &&
            sig[0] == 'P' && sig[1] == 'E' && sig[2] == 0 && sig[3] == 0) {
            unsigned char coff[20];
            if (fread(coff, 1, 20, pf) == 20) {
                uint16_t chars = rd16(coff + 18);
                ret = (chars & 0x2000) == 0; /* not a DLL */
            }
        }
        fclose(pf);
        return ret;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* per-state context                                                   */

typedef struct {
    char *url;
    char *mirror;
} UrlDir;

typedef struct {
    char *dir;
    char *base;
} UrlOrigin;

struct TinycUrlCtx {
    UrlDir *inc;
    int nb_inc;
    UrlDir *lib;
    int nb_lib;
    UrlOrigin *origins;
    int nb_origins;
    char **attempted;
    int nb_attempted;
    int attempts_loaded; /* the persisted attempt log was merged in */
    char *staged_exec;
    char *staged_dir;
    /* fetched single files handed out by tinyc_url_fetch_file */
    char **fetched;
    int nb_fetched;
};

TinycUrlCtx *tinyc_url_ctx_new(void)
{
    return (TinycUrlCtx *)calloc(1, sizeof(TinycUrlCtx));
}

static void ctx_track_fetched(TinycUrlCtx *ctx, char *path)
{
    ctx->fetched = (char **)realloc(ctx->fetched,
                                    (ctx->nb_fetched + 1) * sizeof(char *));
    ctx->fetched[ctx->nb_fetched++] = path;
}

static void free_dirs(UrlDir *dirs, int n)
{
    int i;
    for (i = 0; i < n; i++) { free(dirs[i].url); free(dirs[i].mirror); }
    free(dirs);
}

void tinyc_url_ctx_free(TinycUrlCtx *ctx)
{
    int i;
    if (!ctx) return;
    free_dirs(ctx->inc, ctx->nb_inc);
    free_dirs(ctx->lib, ctx->nb_lib);
    for (i = 0; i < ctx->nb_origins; i++) {
        free(ctx->origins[i].dir);
        free(ctx->origins[i].base);
    }
    free(ctx->origins);
    for (i = 0; i < ctx->nb_attempted; i++) free(ctx->attempted[i]);
    free(ctx->attempted);
    for (i = 0; i < ctx->nb_fetched; i++) free(ctx->fetched[i]);
    free(ctx->fetched);
    free(ctx->staged_exec);
    free(ctx->staged_dir);
    free(ctx);
}

static const char *ctx_mirror_for(TinycUrlCtx *ctx, const char *url, int kind)
{
    UrlDir **list = kind ? &ctx->lib : &ctx->inc;
    int *count = kind ? &ctx->nb_lib : &ctx->nb_inc;
    int i;
    char *hash, *mirror;
    size_t n;
    for (i = 0; i < *count; i++)
        if (strcmp((*list)[i].url, url) == 0)
            return (*list)[i].mirror;
    hash = tinyc_url_hash_str(url);
    if (!hash) return NULL;
    n = strlen(tinyc_url_cache_root()) + strlen(hash) + 8;
    mirror = (char *)malloc(n);
    if (!mirror) { free(hash); return NULL; }
    snprintf(mirror, n, "%s/d/%s", tinyc_url_cache_root(), hash);
    free(hash);
    if (mkdir_p(mirror) != 0) { free(mirror); return NULL; }
    *list = (UrlDir *)realloc(*list, (*count + 1) * sizeof(UrlDir));
    (*list)[*count].url = xstrdup(url);
    (*list)[*count].mirror = mirror;
    (*count)++;
    tinyc_url_ctx_add_origin(ctx, mirror, url);
    return mirror;
}

const char *tinyc_url_ctx_add_dir(TinycUrlCtx *ctx, const char *url, int kind)
{
    return ctx_mirror_for(ctx, url, kind);
}

int tinyc_url_ctx_dir_count(TinycUrlCtx *ctx, int kind)
{
    return kind ? ctx->nb_lib : ctx->nb_inc;
}

void tinyc_url_ctx_dir_at(TinycUrlCtx *ctx, int kind, int index,
                          const char **url, const char **mirror)
{
    UrlDir *list = kind ? ctx->lib : ctx->inc;
    *url = list[index].url;
    *mirror = list[index].mirror;
}

const char *tinyc_url_ctx_dir_url(TinycUrlCtx *ctx, const char *local_dir)
{
    int i;
    for (i = 0; i < ctx->nb_inc; i++)
        if (strcmp(ctx->inc[i].mirror, local_dir) == 0) return ctx->inc[i].url;
    for (i = 0; i < ctx->nb_lib; i++)
        if (strcmp(ctx->lib[i].mirror, local_dir) == 0) return ctx->lib[i].url;
    return tinyc_url_ctx_origin(ctx, local_dir);
}

void tinyc_url_ctx_add_origin(TinycUrlCtx *ctx, const char *local_dir,
                              const char *base_url)
{
    int i;
    for (i = 0; i < ctx->nb_origins; i++)
        if (strcmp(ctx->origins[i].dir, local_dir) == 0) return;
    ctx->origins = (UrlOrigin *)realloc(ctx->origins,
                                        (ctx->nb_origins + 1) * sizeof(UrlOrigin));
    ctx->origins[ctx->nb_origins].dir = xstrdup(local_dir);
    ctx->origins[ctx->nb_origins].base = xstrdup(base_url);
    ctx->nb_origins++;
}

const char *tinyc_url_ctx_origin(TinycUrlCtx *ctx, const char *local_dir)
{
    int i;
    if (!local_dir) return NULL;
    for (i = 0; i < ctx->nb_origins; i++)
        if (strcmp(ctx->origins[i].dir, local_dir) == 0)
            return ctx->origins[i].base;
    return NULL;
}

/* Fetch attempts persist across processes: the cache root holds
 * an attempt log, one "<unix-seconds> <key>" line per attempted
 * fetch, so a name one process found missing in one directory
 * (the 404 probes of an include closure) is not requested from
 * that directory again by the next process. A key names the
 * destination slot and the URL, so an entry only ever suppresses
 * the exact fetch it records. Entries live for
 * TINYC_URL_ATTEMPT_TTL seconds; a stale entry simply lets the
 * name be probed again, so a resource that appears on the server
 * later is picked up within a day. The log is best-effort:
 * appends are single lines, a torn line never equals a full key,
 * and a compaction rewrite that loses a concurrent append costs
 * at most one re-probe. */
#define TINYC_URL_ATTEMPT_TTL 86400
#define TINYC_URL_ATTEMPT_LOAD_CAP 16384

static void attempts_path(char *buf, size_t size)
{
    snprintf(buf, size, "%s/attempted.log", tinyc_url_cache_root());
}

static void ctx_attempt_push(TinycUrlCtx *ctx, const char *key)
{
    ctx->attempted = (char **)realloc(ctx->attempted,
                                      (ctx->nb_attempted + 1) * sizeof(char *));
    ctx->attempted[ctx->nb_attempted++] = xstrdup(key);
}

static void ctx_load_attempts(TinycUrlCtx *ctx)
{
    char path[4400], line[4400];
    FILE *f;
    long now, total = 0, kept = 0;
    if (ctx->attempts_loaded) return;
    ctx->attempts_loaded = 1;
    attempts_path(path, sizeof path);
    f = fopen(path, "r");
    if (!f) return;
    now = (long)time(NULL);
    while (fgets(line, sizeof line, f)) {
        char *sp = strchr(line, ' ');
        long ts;
        size_t n;
        if (!sp) continue;
        ts = strtol(line, NULL, 10);
        total++;
        if (now - ts >= TINYC_URL_ATTEMPT_TTL) continue;
        n = strlen(sp + 1);
        while (n && (sp[1 + n - 1] == '\n' || sp[1 + n - 1] == '\r'))
            sp[1 + --n] = 0;
        if (n == 0 || ctx->nb_attempted >= TINYC_URL_ATTEMPT_LOAD_CAP)
            continue;
        if (!tinyc_url_ctx_attempted(ctx, sp + 1)) {
            ctx_attempt_push(ctx, sp + 1);
            kept++;
        }
    }
    fclose(f);
    /* Compact when the log is mostly expired lines: rewrite it
     * with the entries this load kept. */
    if (total > 4096 && kept < total / 2) {
        char tmp[4400];
        FILE *out;
        int i;
        snprintf(tmp, sizeof tmp, "%s.part-%ld", path, (long)
#ifndef _WIN32
                 getpid()
#else
                 GetCurrentProcessId()
#endif
                 );
        out = fopen(tmp, "w");
        if (out) {
            for (i = 0; i < ctx->nb_attempted; i++)
                fprintf(out, "%ld %s\n", now, ctx->attempted[i]);
            fclose(out);
            rename(tmp, path);
        }
    }
}

int tinyc_url_ctx_attempted(TinycUrlCtx *ctx, const char *key)
{
    int i;
    ctx_load_attempts(ctx);
    for (i = 0; i < ctx->nb_attempted; i++)
        if (strcmp(ctx->attempted[i], key) == 0) return 1;
    return 0;
}

void tinyc_url_ctx_note_attempt(TinycUrlCtx *ctx, const char *key)
{
    char path[4400];
    FILE *f;
    if (tinyc_url_ctx_attempted(ctx, key)) return;
    ctx_attempt_push(ctx, key);
    attempts_path(path, sizeof path);
    f = fopen(path, "a");
    if (f) {
        fprintf(f, "%ld %s\n", (long)time(NULL), key);
        fclose(f);
    }
}

void tinyc_url_ctx_stage_exec(TinycUrlCtx *ctx, const char *exec_path,
                              const char *pkg_dir)
{
    free(ctx->staged_exec);
    free(ctx->staged_dir);
    ctx->staged_exec = xstrdup(exec_path);
    ctx->staged_dir = xstrdup(pkg_dir);
#ifndef _WIN32
    chmod(exec_path, 0755);
#endif
}

const char *tinyc_url_ctx_staged_exec(TinycUrlCtx *ctx, const char **pkg_dir)
{
    if (pkg_dir) *pkg_dir = ctx->staged_dir;
    return ctx->staged_exec;
}

/* ------------------------------------------------------------------ */
/* running a staged binary package                                     */

int tinyc_url_run_staged(TinycUrlCtx *ctx, int argc, char **argv)
{
    const char *pkg_dir = NULL;
    const char *exec_path = tinyc_url_ctx_staged_exec(ctx, &pkg_dir);
    if (!exec_path) return -1;
#ifdef _WIN32
    {
        /* The program's own directory is the first DLL search
         * location for a Windows child process, which is exactly
         * the package directory; nothing else needs setting up. */
        char cmd[8192];
        size_t off = 0;
        int i;
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        DWORD code = 0;
        off += (size_t)snprintf(cmd + off, sizeof cmd - off, "\"%s\"",
                                exec_path);
        for (i = 1; i < argc && off < sizeof cmd - 2; i++)
            off += (size_t)snprintf(cmd + off, sizeof cmd - off, " \"%s\"",
                                    argv[i]);
        memset(&si, 0, sizeof si);
        si.cb = sizeof si;
        memset(&pi, 0, sizeof pi);
        if (!CreateProcessA(exec_path, cmd, NULL, NULL, TRUE, 0, NULL,
                            pkg_dir, &si, &pi))
            return -1;
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return (int)code;
    }
#else
    {
        pid_t pid;
        int status = 0;
        fflush(NULL);
        pid = fork();
        if (pid < 0) return -1;
        if (pid == 0) {
            char **cargv = (char **)malloc((argc + 1) * sizeof(char *));
            int i;
            cargv[0] = (char *)exec_path;
            for (i = 1; i < argc; i++) cargv[i] = argv[i];
            cargv[argc] = NULL;
            if (pkg_dir) {
                const char *old = getenv("LD_LIBRARY_PATH");
                if (old && *old) {
                    char *joined = (char *)malloc(strlen(pkg_dir) +
                                                  strlen(old) + 2);
                    sprintf(joined, "%s:%s", pkg_dir, old);
                    setenv("LD_LIBRARY_PATH", joined, 1);
                } else {
                    setenv("LD_LIBRARY_PATH", pkg_dir, 1);
                }
            }
            execv(exec_path, cargv);
            _exit(127);
        }
        while (waitpid(pid, &status, 0) < 0)
            if (errno != EINTR) return -1;
        if (WIFEXITED(status)) return WEXITSTATUS(status);
        if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
        return -1;
    }
#endif
}
