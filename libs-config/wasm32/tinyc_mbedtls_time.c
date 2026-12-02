/* tinyc_mbedtls_time.c — calendar conversion for the wasm32
 * Mbed TLS build.
 *
 * The configuration sets MBEDTLS_PLATFORM_GMTIME_R_ALT: the wasm
 * C library supplies no calendar-conversion functions (its
 * <time.h> declares none), so platform_util.c leaves
 * mbedtls_platform_gmtime_r() to the build. The conversion is
 * the civil-from-days algorithm (Howard Hinnant), proleptic
 * Gregorian, in UTC — the same conversion the wasm curl build
 * carries for its own gmtime_r. Wall-clock time itself comes
 * from the host through the C library's time().
 */
#include "common.h"

#if defined(MBEDTLS_HAVE_TIME_DATE) && \
    defined(MBEDTLS_PLATFORM_GMTIME_R_ALT)

#include "mbedtls/platform.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/platform_time.h"

#include <sys/time.h>
#include <time.h>

/* WASI clock_time_get (module wasi_snapshot_preview1): id 0 is
 * the wall clock, id 1 the monotonic clock; writes a nanosecond
 * count and returns a WASI errno, 0 on success. */
extern unsigned short clock_time_get(unsigned int id,
                                     unsigned long long precision,
                                     unsigned long long *result);

#if defined(MBEDTLS_PLATFORM_MS_TIME_ALT)
/* The library's millisecond clock, from the host monotonic
 * clock — the CLOCK_MONOTONIC frame the native implementation
 * of mbedtls_ms_time() reads. */
mbedtls_ms_time_t mbedtls_ms_time(void)
{
    unsigned long long ns = 0;

    if (clock_time_get(1, 0, &ns) != 0) {
        return (mbedtls_ms_time_t) time(NULL) * 1000;
    }
    return (mbedtls_ms_time_t) (ns / 1000000ULL);
}
#endif /* MBEDTLS_PLATFORM_MS_TIME_ALT */

/* gettimeofday for timing.c, whose non-Windows path reads the
 * wall clock through it; the wasm C library does not supply it.
 * The build compiles the library with
 * -Dgettimeofday=tinyc_mbedtls_gettimeofday so the name stays
 * private to this unit. The value is the host wall clock, read
 * through timespec_get — the same source the wasm curl build's
 * own gettimeofday uses. */
int tinyc_mbedtls_gettimeofday(struct timeval *tv, void *tz)
{
    struct timespec ts;

    (void) tz;
    if (tv == NULL) {
        return -1;
    }
    if (timespec_get(&ts, TIME_UTC) == 0) {
        return -1;
    }
    tv->tv_sec = ts.tv_sec;
    tv->tv_usec = ts.tv_nsec / 1000;
    return 0;
}

struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *tt,
                                     struct tm *tm_buf)
{
    long long t = (long long) *tt;
    long long days = t / 86400;
    long secs = (long) (t - days * 86400);
    long long z, era;
    unsigned doe, yoe, doy, mp;
    long long y;
    unsigned d, m;

    if (secs < 0) {
        secs += 86400;
        days -= 1;
    }
    tm_buf->tm_sec = (int) (secs % 60);
    tm_buf->tm_min = (int) ((secs / 60) % 60);
    tm_buf->tm_hour = (int) (secs / 3600);
    /* 1970-01-01 was a Thursday (wday 4). */
    tm_buf->tm_wday = (int) (((days % 7) + 7 + 4) % 7);

    z = days + 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = (unsigned) (z - era * 146097);
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = (long long) yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += (m <= 2);

    tm_buf->tm_mday = (int) d;
    tm_buf->tm_mon = (int) (m - 1);
    tm_buf->tm_year = (int) (y - 1900);
    {
        static const int cum[12] = {
            0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334
        };
        int leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
        tm_buf->tm_yday = cum[tm_buf->tm_mon] + tm_buf->tm_mday - 1 +
                          (leap && tm_buf->tm_mon > 1 ? 1 : 0);
    }
    tm_buf->tm_isdst = 0;
    tm_buf->tm_gmtoff = 0;
    tm_buf->tm_zone = "UTC";
    return tm_buf;
}

#endif /* MBEDTLS_HAVE_TIME_DATE && MBEDTLS_PLATFORM_GMTIME_R_ALT */
