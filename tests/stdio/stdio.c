/* stdio.c - acceptance payload for the platform library's
 * stdio surface (round 151).  One bare flat program, the
 * same source on all three architectures:
 *
 *   1. the printf battery: the full conversion set, printed
 *      to the console (serial + display); the harness
 *      compares the serial transcript verbatim and checks
 *      the text reached the screen on a screendump;
 *   2. the sscanf battery: parses, asserted in the payload
 *      and digested to the console;
 *   3. console input: the harness types two lines into the
 *      serial line; the payload reads them with getchar /
 *      ungetc / fgets / fscanf(stdin) and echoes the pieces;
 *   4. the file legs, over the suite's stand-in file-service
 *      backend (testfs): fopen / fread / fseek / ftell,
 *      the fd layer sharing the same objects, writes that
 *      must land in the image, stat and directory
 *      enumeration.  The image is dumped over the serial
 *      line afterwards and the harness verifies its final
 *      bytes.
 *
 * The only backend-specific line in this file is the
 * tinycplat_stdio_bind_fs() call in main: every file call
 * below it is plain stdio / fd / stat / dirent spelling,
 * identical whatever backend is bound - which is the
 * suite's back-end-independence assertion, stated in the
 * round's CHECK.
 */

#include <stdio.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include "tinycplat.h"
#include "tinycplat-stdio.h"
#include "testfs.h"

/* ------------------------------------------------------------------ */
/* tiny local helpers (the freestanding set has no string.h)           */
/* ------------------------------------------------------------------ */

static int s_eq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int mem_eq(const unsigned char *a, const unsigned char *b,
                  unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

static void mem_copy(unsigned char *d, const unsigned char *s,
                     unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
}

static unsigned pattern(unsigned i)
{
    return (i * 7 + 3) & 0xFF;
}

static int fail(int code)
{
    char buf[40];
    int i = 0;
    const char *pfx = "STDIO-FAIL ";
    while (*pfx)
        buf[i++] = *pfx++;
    if (code >= 100)
        buf[i++] = (char)('0' + code / 100 % 10);
    if (code >= 10)
        buf[i++] = (char)('0' + code / 10 % 10);
    buf[i++] = (char)('0' + code % 10);
    buf[i++] = '\n';
    buf[i] = 0;
    tinycplat_puts(buf);
    return code;
}

#define REQUIRE(cond, code) \
    do { if (!(cond)) return fail(code); } while (0)

/* ------------------------------------------------------------------ */
/* phase 1: the printf battery                                         */
/* ------------------------------------------------------------------ */

static int vp(const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vprintf(fmt, ap);
    va_end(ap);
    return r;
}

static int vf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfprintf(f, fmt, ap);
    va_end(ap);
    return r;
}

static int vsn(char *s, unsigned long n, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(s, n, fmt, ap);
    va_end(ap);
    return r;
}

static void printf_battery(void)
{
    char b[8], b2[32], b3[32];
    int n, nn;
    volatile double z = 0.0;
    double inf = 1.0 / z;
    double nanv = 0.0 / z;

    printf("[%d][%i][%u][%x][%X][%o][%c][%s][%%]\n",
           -42, 42, 3000000000u, 0xdeadbeefu, 0xABCu, 0755,
           'A', "str");
    printf("[%5d|%-5d|%05d|%+d|% d|%#x|%#o]\n",
           42, 42, 42, 42, 42, 255, 8);
    printf("[%hhd][%hd][%ld][%lld][%llu][%zu]\n",
           300, 70000, -1234567890123L, 9223372036854775807LL,
           18446744073709551615ULL, (size_t)12345);
    printf("[%p][%p][%s]\n", (void *)(unsigned long)0x1234abcd,
           (void *)0, (char *)0);
    printf("[%.5d|%08.3d|]\n", 42, 42);
    printf("[%8.3s|%-8.3s|]\n", "hello", "hello");
    printf("[%f][%.2f][%.0f][%.0f][%.0f]\n",
           3.25, 3.14159, 2.5, 3.5, 0.5);
    printf("[%.10f][%e][%.3e]\n", 1.0 / 3.0, 12345.678,
           0.000123456);
    printf("[%g][%g][%g][%.17g]\n", 0.000012345, 123456.0,
           1234567.0, 0.1);
    printf("[%f][%f][%f]\n", 1e20, -0.0, inf);
    printf("[%s][%Lf][%.2Lf]\n", nanv != nanv ? "nan" : "num",
           1.5L, 3.25L);
    n = snprintf(b, sizeof b, "%s", "0123456789ABCDEF");
    printf("SN1 n=%d s=%s\n", n, b);
    nn = 0;
    sprintf(b2, "abc%n", &nn);
    printf("SN2 n=%d s=%s\n", nn, b2);
    n = vsn(b3, sizeof b3, "V%d", 3);
    printf("SN3 n=%d s=%s\n", n, b3);
    vp("VP %d\n", 7);
    vf(stdout, "VF %d\n", 9);
    fprintf(stderr, "FE %d\n", 11);
}

/* ------------------------------------------------------------------ */
/* phase 2: the sscanf battery                                         */
/* ------------------------------------------------------------------ */

static int sscanf_battery(void)
{
    int i1, i2, i3, n;
    unsigned long long ull;
    signed char sch;
    float fv;
    double d1, d2, d3;
    char w1[32], w2[32];
    char c1, c2;
    void *pv;

    REQUIRE(sscanf("42 abc 3.5", "%d %s %f", &i1, w1, &fv) == 3,
            101);
    REQUIRE(i1 == 42 && s_eq(w1, "abc") && fv == 3.5f, 102);
    REQUIRE(sscanf("0x1F 010 -77", "%i %i %i", &i1, &i2, &i3) == 3,
            103);
    REQUIRE(i1 == 31 && i2 == 8 && i3 == -77, 104);
    REQUIRE(sscanf("12345", "%3d%2d", &i1, &i2) == 2, 105);
    REQUIRE(i1 == 123 && i2 == 45, 106);
    REQUIRE(sscanf("abcXYZ", "%[a-z]", w1) == 1 &&
            s_eq(w1, "abc"), 107);
    REQUIRE(sscanf("hi,there", "%[^,]", w1) == 1 &&
            s_eq(w1, "hi"), 108);
    REQUIRE(sscanf("a b", "%c%c", &c1, &c2) == 2, 109);
    REQUIRE(c1 == 'a' && c2 == ' ', 110);
    REQUIRE(sscanf("10 20", "%*d %d", &i1) == 1 && i1 == 20, 111);
    REQUIRE(sscanf("xyz", "%d", &i1) == 0, 112);
    REQUIRE(sscanf("", "%d", &i1) == EOF, 113);
    REQUIRE(sscanf("3.25 1e3 -0.5", "%lf %lf %lf",
                   &d1, &d2, &d3) == 3, 114);
    REQUIRE(d1 == 3.25 && d2 == 1000.0 && d3 == -0.5, 115);
    REQUIRE(sscanf("18446744073709551615 300", "%llu %hhd",
                   &ull, &sch) == 2, 116);
    REQUIRE(ull == 18446744073709551615ULL && sch == 44, 117);
    REQUIRE(sscanf("0x1234", "%p", &pv) == 1, 118);
    REQUIRE(pv == (void *)(unsigned long)0x1234, 119);
    n = 0;
    REQUIRE(sscanf("ab cd", "%s%n", w2, &n) == 1, 120);
    REQUIRE(s_eq(w2, "ab") && n == 2, 121);
    printf("SS %d %d %d %d %d %s %s\n", 31, 8, -77, 123, 45,
           "abc", "hi");
    printf("SSCANF-OK\n");
    return 0;
}

/* ------------------------------------------------------------------ */
/* phase 3: console input                                              */
/* ------------------------------------------------------------------ */

static int input_phase(void)
{
    char line[64], word[32];
    int c, iv, a, b;
    float fv;

    printf("STDIO-INPUT-READY\n");
    fflush(stdout);
    c = getchar();
    REQUIRE(c == 'T', 201);
    REQUIRE(ungetc(c, stdin) == 'T', 202);
    REQUIRE(fgets(line, sizeof line, stdin) == line, 203);
    REQUIRE(sscanf(line, "%31s %d %f", word, &iv, &fv) == 3, 204);
    printf("ECHO %s %d %.1f\n", word, iv, fv);

    printf("STDIO-INPUT-READY2\n");
    fflush(stdout);
    REQUIRE(fscanf(stdin, "%d %d", &a, &b) == 2, 205);
    printf("SUM %d\n", a + b);
    return 0;
}

/* ------------------------------------------------------------------ */
/* phase 4: the file legs (stand-in backend bound in main)             */
/* ------------------------------------------------------------------ */

static const char HELLO_TEXT[] =
    "Hello, flat world!\nSecond line 12345\n";

static int file_phase(void)
{
    struct stat st;
    FILE *f;
    int fd, i, rc;
    unsigned char buf[700];
    unsigned sum;
    fpos_t pos;

    /* stat family against the fixture facts */
    REQUIRE(stat("/HELLO.TXT", &st) == 0, 301);
    printf("STAT %llu %d %lld %lld\n",
           (unsigned long long)st.st_size, S_ISREG(st.st_mode),
           (long long)st.st_mtime, (long long)st.st_atime);
    REQUIRE(st.st_size == 37 && S_ISREG(st.st_mode) &&
            st.st_mtime == 1700000000LL && st.st_atime == 0, 302);
    REQUIRE(lstat("/HELLO.TXT", &st) == 0 &&
            st.st_size == 37, 303);
    REQUIRE(stat("/SUB", &st) == 0 && S_ISDIR(st.st_mode), 304);
    errno = 0;
    REQUIRE(stat("/NOPE", &st) == -1 && errno == ENOENT, 305);

    /* read path: fread, ftell, fseek, fgetpos/fsetpos, feof */
    f = fopen("/HELLO.TXT", "r");
    REQUIRE(f != NULL, 306);
    REQUIRE(fread(buf, 1, 10, f) == 10 && ftell(f) == 10, 307);
    REQUIRE(fgetc(f) == 't', 308);      /* byte at index 10 */
    REQUIRE(fseek(f, 7, SEEK_SET) == 0 && fgetc(f) == 'f', 309);
    REQUIRE(fgetpos(f, &pos) == 0 && pos == 8, 310);
    REQUIRE(fread(buf, 1, 4, f) == 4, 311);
    REQUIRE(fsetpos(f, &pos) == 0 && fgetc(f) == 'l', 312);
    rewind(f);
    REQUIRE(ftell(f) == 0 && fgetc(f) == 'H', 313);
    REQUIRE(fseek(f, 0, SEEK_END) == 0 && ftell(f) == 37, 314);
    REQUIRE(fgetc(f) == EOF && feof(f), 315);
    clearerr(f);
    REQUIRE(!feof(f) && !ferror(f), 316);
    REQUIRE(fseek(f, 0, SEEK_SET) == 0, 317);
    REQUIRE(fread(buf, 1, 64, f) == 37, 318);
    sum = 0;
    for (i = 0; i < 37; i++)
        sum += buf[i];
    printf("HELLO-SUM %u\n", sum);
    REQUIRE(mem_eq(buf, (const unsigned char *)HELLO_TEXT, 37),
            319);
    REQUIRE(fclose(f) == 0, 320);

    /* the fd layer on the same object */
    fd = open("/DATA.BIN", O_RDONLY);
    REQUIRE(fd >= 3, 321);
    REQUIRE(read(fd, buf, 100) == 100, 322);
    for (i = 0; i < 100; i++)
        REQUIRE(buf[i] == pattern((unsigned)i), 323);
    f = fdopen(fd, "r");
    REQUIRE(f != NULL && fileno(f) == fd, 324);
    REQUIRE(fread(buf, 1, 50, f) == 50, 325);
    for (i = 0; i < 50; i++)
        REQUIRE(buf[i] == pattern(100 + (unsigned)i), 326);
    REQUIRE(lseek(fd, 0, SEEK_SET) == 0, 327);
    REQUIRE(fgetc(f) == (int)pattern(0), 328);
    REQUIRE(fstat(fd, &st) == 0 && st.st_size == 4096, 329);
    REQUIRE(close(fd) == 0, 330);

    /* write path: create, buffered write across the buffer
     * boundary, flush, close; the bytes must land */
    f = fopen("/OUT.TXT", "w");
    REQUIRE(f != NULL, 331);
    REQUIRE(fprintf(f, "OUT %d\n", 42) == 7, 332);
    for (i = 0; i < 600; i++)
        buf[i] = (unsigned char)pattern(1000 + (unsigned)i);
    REQUIRE(fwrite(buf, 1, 600, f) == 600, 333);
    REQUIRE(fflush(f) == 0, 334);
    REQUIRE(stat("/OUT.TXT", &st) == 0 && st.st_size == 607, 335);
    REQUIRE(fclose(f) == 0, 336);
    f = fopen("/OUT.TXT", "a");
    REQUIRE(f != NULL, 337);
    REQUIRE(fputs("TAIL\n", f) == 0, 338);
    REQUIRE(fclose(f) == 0, 339);
    f = fopen("/OUT.TXT", "r+");
    REQUIRE(f != NULL, 340);
    REQUIRE(fseek(f, 10, SEEK_SET) == 0, 341);
    REQUIRE(fwrite("XYZ", 1, 3, f) == 3, 342);
    REQUIRE(lseek(fileno(f), 0, SEEK_END) == 612, 343);
    REQUIRE(fclose(f) == 0, 344);

    /* read the result back and compare every byte */
    {
        unsigned char want[612];
        mem_copy(want, (const unsigned char *)"OUT 42\n", 7);
        for (i = 0; i < 600; i++)
            want[7 + i] = (unsigned char)pattern(1000 + (unsigned)i);
        want[10] = 'X';
        want[11] = 'Y';
        want[12] = 'Z';
        mem_copy(want + 607, (const unsigned char *)"TAIL\n", 5);
        f = fopen("/OUT.TXT", "r");
        REQUIRE(f != NULL, 345);
        REQUIRE(fread(buf, 1, 700, f) == 612, 346);
        REQUIRE(mem_eq(buf, want, 612), 347);
        REQUIRE(fclose(f) == 0, 348);
    }

    /* fopen of a path the namespace cannot hold */
    errno = 0;
    REQUIRE(fopen("/NO/FILE", "w") == NULL && errno == ENOENT,
            349);

    /* directory enumeration, with the guest-written file in
     * the listing */
    {
        DIR *d = opendir("/");
        struct dirent *de;
        char names[6][40];
        int nnames = 0, seen_out = 0;
        long cookie;
        char first[40], third[40], again[40];
        REQUIRE(d != NULL, 350);
        while ((de = readdir(d)) != NULL) {
            int j = 0;
            printf("DIR %s %d\n", de->d_name, de->d_type);
            if (s_eq(de->d_name, "OUT.TXT"))
                seen_out = 1;
            if (nnames < 6) {
                while (de->d_name[j] && j < 39) {
                    names[nnames][j] = de->d_name[j];
                    j++;
                }
                names[nnames][j] = 0;
                nnames++;
            }
        }
        REQUIRE(nnames == 4 && seen_out, 351);
        rewinddir(d);
        de = readdir(d);
        REQUIRE(de != NULL, 352);
        {
            int j = 0;
            while (de->d_name[j] && j < 39) {
                first[j] = de->d_name[j];
                j++;
            }
            first[j] = 0;
        }
        REQUIRE(s_eq(first, names[0]), 353);
        de = readdir(d);            /* second entry */
        REQUIRE(de != NULL, 354);
        cookie = telldir(d);
        de = readdir(d);            /* third entry */
        REQUIRE(de != NULL, 355);
        {
            int j = 0;
            while (de->d_name[j] && j < 39) {
                third[j] = de->d_name[j];
                j++;
            }
            third[j] = 0;
        }
        seekdir(d, cookie);
        de = readdir(d);
        REQUIRE(de != NULL, 356);
        {
            int j = 0;
            while (de->d_name[j] && j < 39) {
                again[j] = de->d_name[j];
                j++;
            }
            again[j] = 0;
        }
        REQUIRE(s_eq(third, again), 357);
        REQUIRE(closedir(d) == 0, 358);
    }

    printf("STDIO-FILES-OK\n");
    (void)rc;
    return 0;
}

/* ------------------------------------------------------------------ */
/* phase 4b: the service lifecycle gate.  A test gate query           */
/* stands in for the framework's state machine; the file surface      */
/* only consumes the state.                                           */
/* ------------------------------------------------------------------ */

static tinycplat_stdio_svc_state_t svc_state_var;
static tinycplat_stdio_svc_state_t svc_query(void *ctx)
{
    (void)ctx;
    return svc_state_var;
}

static int gate_phase(void)
{
    FILE *f;
    struct stat st;
    const char *nm;
    static const char rn[] = "restarting";
    unsigned i = 0;

    nm = tinycplat_stdio_svc_state_name(TINYCPLAT_STDIO_SVC_RESTARTING);
    while (rn[i] && nm[i] == rn[i])
        i++;
    if (rn[i] || nm[i])
        return fail(89);

    svc_state_var = TINYCPLAT_STDIO_SVC_READY;
    tinycplat_stdio_bind_fs_gate(svc_query, 0);

    /* STARTING: a new operation fails at once, with the
     * named not-ready error; the query surface still works */
    svc_state_var = TINYCPLAT_STDIO_SVC_STARTING;
    if (tinycplat_stdio_fs_available() != 0)
        return fail(90);
    if (tinycplat_stdio_fs_state() != TINYCPLAT_STDIO_SVC_STARTING)
        return fail(91);
    errno = 0;
    if (fopen("/HELLO.TXT", "r") != NULL || errno != ENOTCONN)
        return fail(92);
    errno = 0;
    if (stat("/HELLO.TXT", &st) != -1 || errno != ENOTCONN)
        return fail(93);
    tinycplat_puts("SVC-STARTING-ENOTCONN\n");

    /* CLOSED: the same named error */
    svc_state_var = TINYCPLAT_STDIO_SVC_CLOSED;
    errno = 0;
    if (opendir("/") != NULL || errno != ENOTCONN)
        return fail(94);
    tinycplat_puts("SVC-CLOSED-ENOTCONN\n");

    /* READY: the surface serves again */
    svc_state_var = TINYCPLAT_STDIO_SVC_READY;
    if (tinycplat_stdio_fs_available() != 1)
        return fail(95);
    f = fopen("/HELLO.TXT", "r");
    if (!f)
        return fail(96);
    if (fgetc(f) != 'H')
        return fail(97);
    if (fseek(f, 30, SEEK_SET) != 0)
        return fail(97);
    tinycplat_puts("SVC-READY-OK\n");

    /* the service drops mid-stream (RESTARTING): the next
     * read on the live handle, and the close, fail with the
     * named disconnected error */
    svc_state_var = TINYCPLAT_STDIO_SVC_RESTARTING;
    errno = 0;
    if (fgetc(f) != EOF || !ferror(f) || errno != ECONNRESET)
        return fail(98);
    errno = 0;
    if (fclose(f) != EOF || errno != ECONNRESET)
        return fail(99);
    tinycplat_puts("SVC-DROP-ECONNRESET\n");

    /* READY again after the restart: usable once more */
    svc_state_var = TINYCPLAT_STDIO_SVC_READY;
    f = fopen("/HELLO.TXT", "r");
    if (!f || fgetc(f) != 'H')
        return fail(100);
    fclose(f);
    tinycplat_puts("SVC-BACK-OK\n");
    return 0;
}

/* ------------------------------------------------------------------ */
/* phase 5: dump the stand-in image for the harness                    */
/* ------------------------------------------------------------------ */

static const char B64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void dump_image(void)
{
    unsigned i;
    int col = 0;
    tinycplat_serial_write("STDIO-IMAGE-BEGIN\n", 18);
    for (i = 0; i < testfs_image_size; i += 3) {
        unsigned a = testfs_image[i];
        unsigned b = i + 1 < testfs_image_size
                     ? testfs_image[i + 1] : 0;
        unsigned c = i + 2 < testfs_image_size
                     ? testfs_image[i + 2] : 0;
        tinycplat_serial_putc(B64[a >> 2]);
        tinycplat_serial_putc(B64[((a & 3) << 4) | (b >> 4)]);
        tinycplat_serial_putc(i + 1 < testfs_image_size
                              ? B64[((b & 15) << 2) | (c >> 6)] : '=');
        tinycplat_serial_putc(i + 2 < testfs_image_size
                              ? B64[c & 63] : '=');
        col += 4;
        if (col >= 76) {
            tinycplat_serial_putc('\n');
            col = 0;
        }
    }
    tinycplat_serial_write("\nSTDIO-IMAGE-END\n", 16);
}

#if defined(TINYCPLAT_ARCH_X86_64)
/* x86 harness setup, the same page-table extension the PCIe
 * and display payloads use: the boot stub identity-maps
 * 0..8 MiB; the ACPI tables and the ECAM/BAR windows the
 * display path reads live higher. */
static uint64_t pd_extra[2][512] __attribute__((aligned(4096)));

static int map_full_4g(void)
{
    uint64_t cr3 = tinycplat_read_cr3() & ~0xFFFul;
    uint64_t *pml4 = (uint64_t *)(unsigned long)cr3;
    uint64_t *pdpt, *pd;
    int i, g;
    if (!pml4[0])
        return -1;
    pdpt = (uint64_t *)(unsigned long)(pml4[0] & ~0xFFFul);
    for (g = 0; g < 4; g++) {
        if (pdpt[g]) {
            pd = (uint64_t *)(unsigned long)(pdpt[g] & ~0xFFFul);
        } else {
            if (g == 0 || g > 2)
                return -1;
            pd = pd_extra[g - 1];
            for (i = 0; i < 512; i++)
                pd[i] = 0;
            pdpt[g] = (uint64_t)(unsigned long)pd | 3;
        }
        for (i = 0; i < 512; i++) {
            uint64_t want = ((uint64_t)g << 30) +
                            ((uint64_t)i << 21) | 0x83;
            if (!pd[i])
                pd[i] = want;
        }
    }
    tinycplat_tlb_flush_all();
    return 0;
}
#endif

int main(void)
{
    int rc;
    tinycplat_console_bringup(NULL);
    tinycplat_puts("STDIO-BOOT\n");

#if defined(TINYCPLAT_ARCH_X86_64)
    if (map_full_4g() != 0)
        return fail(20);
#endif

    /* the one backend-specific call of the suite: bind the
     * stand-in file service.  Everything after this line is
     * backend-independent spelling. */
    tinycplat_stdio_bind_fs(&testfs_ops);

    printf_battery();
    printf("STDIO-SCREEN-DONE\n");
    fflush(stdout);

    rc = sscanf_battery();
    if (rc)
        return rc;
    rc = input_phase();
    if (rc)
        return rc;
    rc = file_phase();
    if (rc)
        return rc;
    rc = gate_phase();
    if (rc)
        return rc;
    dump_image();
    printf("STDIO-ALL-OK\n");
    return 0;
}
