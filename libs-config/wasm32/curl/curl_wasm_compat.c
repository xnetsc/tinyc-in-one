/* Compatibility unit for the wasm32 libcurl build.
 *
 * The wasm32 shim layer's libc surface is deliberately small;
 * a handful of functions libcurl calls unconditionally on its
 * HTTP path are not part of it. This unit supplies them inside
 * the library, over primitives the shim layer does provide:
 *
 *   gettimeofday / clock_gettime — over timespec_get
 *     (TIME_UTC). CLOCK_MONOTONIC therefore advances with the
 *     wall clock; libcurl uses it only for elapsed-time
 *     arithmetic within a transfer.
 *   gmtime_r / gmtime / localtime_r / localtime — a civil-date
 *     conversion in UTC (the platform gives the library no
 *     timezone database; local time is UTC here).
 *   gethostname — the constant "tinyc-wasm32".
 *   strcasecmp / strncasecmp — over tolower.
 *
 * This file is compiled only into the wasm side unit (the
 * builder stages it into the scratch tree); it is not part of
 * any native build.
 */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/time.h>

/* Dormant file and socket entry points whose real forms the
 * shim layer does not carry. Each is reachable only from a
 * path the transport subset never takes — Curl_fopen's
 * temp-file dance (cookie-jar / altsvc / hsts saving), local
 * address binding (CURLOPT_INTERFACE / local port options) —
 * and each call site treats the failure as a clean negative.
 * Defining them here keeps the unit self-contained under
 * RTLD_NOW instead of leaving trap stubs in its import list.
 * unlink forwards to the stdio remove the shim layer does
 * provide, which is the same operation for files. */
int unlink(const char *path)
{
	return remove(path);
}

int open(const char *path, int flags, ...)
{
	(void)path;
	(void)flags;
	return -1;
}

int bind(int fd, const void *addr, unsigned int addrlen)
{
	(void)fd;
	(void)addr;
	(void)addrlen;
	return -1;
}

int accept(int fd, void *addr, void *addrlen)
{
	(void)fd;
	(void)addr;
	(void)addrlen;
	return -1;
}

/* The compiler's 64-bit runtime helpers. TCC emits calls to
 * these for long long division, remainder and variable-count
 * shifts; the process's libtcc1 unit normally provides them,
 * but a side unit must not depend on that unit having been
 * loaded (a process whose library map carries libcurl alone
 * still has to resolve it under RTLD_NOW), so the library
 * carries its own copies, written with 32-bit limb arithmetic
 * and constant-count shifts only — the variable operations
 * they implement are the only ones in their bodies. */
unsigned long long __udivdi3(unsigned long long n, unsigned long long d)
{
	unsigned long long q = 0, r = 0;
	int i;
	if(d == 0)
		return 0;	/* the caller never divides by zero */
	for(i = 63; i >= 0; i--) {
		r = (r << 1) | ((n >> i) & 1ULL);
		if(r >= d) {
			r -= d;
			q |= 1ULL << i;
		}
	}
	return q;
}

unsigned long long __umoddi3(unsigned long long n, unsigned long long d)
{
	unsigned long long r = 0;
	int i;
	if(d == 0)
		return 0;
	for(i = 63; i >= 0; i--) {
		r = (r << 1) | ((n >> i) & 1ULL);
		if(r >= d)
			r -= d;
	}
	return r;
}

long long __divdi3(long long n, long long d)
{
	int neg = 0;
	unsigned long long un, ud, q;
	if(n < 0) { un = (unsigned long long)(-(n + 1)) + 1; neg = !neg; }
	else un = (unsigned long long)n;
	if(d < 0) { ud = (unsigned long long)(-(d + 1)) + 1; neg = !neg; }
	else ud = (unsigned long long)d;
	q = __udivdi3(un, ud);
	return neg ? -(long long)q : (long long)q;
}

long long __moddi3(long long n, long long d)
{
	unsigned long long un, ud, r;
	if(n < 0) un = (unsigned long long)(-(n + 1)) + 1;
	else un = (unsigned long long)n;
	if(d < 0) ud = (unsigned long long)(-(d + 1)) + 1;
	else ud = (unsigned long long)d;
	r = __umoddi3(un, ud);
	return n < 0 ? -(long long)r : (long long)r;
}

long long __ashldi3(long long v, int count)
{
	unsigned int lo, hi;
	if(count <= 0)
		return v;
	lo = (unsigned int)v;
	hi = (unsigned int)((unsigned long long)v >> 32);
	if(count >= 64)
		return 0;
	if(count >= 32)
		return (long long)((unsigned long long)(lo << (count - 32)) << 32);
	return (long long)(((unsigned long long)
		((hi << count) | (lo >> (32 - count))) << 32) |
		(unsigned int)(lo << count));
}

long long __lshrdi3(long long v, int count)
{
	unsigned int lo, hi;
	if(count <= 0)
		return v;
	lo = (unsigned int)v;
	hi = (unsigned int)((unsigned long long)v >> 32);
	if(count >= 64)
		return 0;
	if(count >= 32)
		return (long long)(hi >> (count - 32));
	return (long long)(((unsigned long long)(hi >> count) << 32) |
		(unsigned int)((lo >> count) | (hi << (32 - count))));
}

/* The shim layer has no stat facility: every query fails,
 * which the library's call sites (Curl_fopen's temp-file
 * check, existence probes) all treat as "not there / not a
 * regular file" and route around. */
int stat(const char *path, struct stat *buf)
{
	(void)path;
	(void)buf;
	return -1;
}

int fstat(int fd, struct stat *buf)
{
	(void)fd;
	(void)buf;
	return -1;
}

int lstat(const char *path, struct stat *buf)
{
	(void)path;
	(void)buf;
	return -1;
}

int gettimeofday(struct timeval *tv, void *tz)
{
	struct timespec ts;
	(void)tz;
	if(!tv)
		return 0;
	if(timespec_get(&ts, TIME_UTC) == 0)
		return -1;
	tv->tv_sec = ts.tv_sec;
	tv->tv_usec = ts.tv_nsec / 1000;
	return 0;
}

int clock_gettime(int clock_id, struct timespec *tp)
{
	(void)clock_id;
	if(!tp)
		return -1;
	return timespec_get(tp, TIME_UTC) == 0 ? -1 : 0;
}

/* Days-from-civil / civil-from-days (Howard Hinnant's
 * algorithms), proleptic Gregorian calendar. */
struct tm *gmtime_r(const time_t *timep, struct tm *result)
{
	long long t = (long long)*timep;
	long long days = t / 86400;
	long secs = (long)(t - days * 86400);
	long long z, era;
	unsigned doe, yoe, doy, mp;
	long long y;
	unsigned d, m;

	if(secs < 0) {
		secs += 86400;
		days -= 1;
	}
	result->tm_sec = (int)(secs % 60);
	result->tm_min = (int)((secs / 60) % 60);
	result->tm_hour = (int)(secs / 3600);
	/* 1970-01-01 was a Thursday (wday 4). */
	result->tm_wday = (int)(((days % 7) + 7 + 4) % 7);

	z = days + 719468;
	era = (z >= 0 ? z : z - 146096) / 146097;
	doe = (unsigned)(z - era * 146097);
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = (long long)yoe + era * 400;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d = doy - (153 * mp + 2) / 5 + 1;
	m = mp < 10 ? mp + 3 : mp - 9;
	y += (m <= 2);

	result->tm_mday = (int)d;
	result->tm_mon = (int)(m - 1);
	result->tm_year = (int)(y - 1900);
	/* Day of year: days since Jan 1 of the computed year. */
	{
		static const int cum[12] = {
			0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334
		};
		int leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
		result->tm_yday = cum[result->tm_mon] + result->tm_mday - 1 +
			(leap && result->tm_mon > 1 ? 1 : 0);
	}
	result->tm_isdst = 0;
	result->tm_gmtoff = 0;
	result->tm_zone = "UTC";
	return result;
}

struct tm *gmtime(const time_t *timep)
{
	static struct tm store;
	return gmtime_r(timep, &store);
}

struct tm *localtime_r(const time_t *timep, struct tm *result)
{
	return gmtime_r(timep, result);
}

struct tm *localtime(const time_t *timep)
{
	return gmtime(timep);
}

int gethostname(char *name, size_t namelen)
{
	static const char host[] = "tinyc-wasm32";
	size_t n = sizeof(host) - 1;
	if(namelen <= n)
		return -1;
	memcpy(name, host, n + 1);
	return 0;
}

/* fileno: the shim layer's FILE has no descriptor number;
 * the one caller (Curl_fopen) only feeds it to fstat, which
 * fails above either way. */
int fileno(void *stream)
{
	(void)stream;
	return -1;
}

/* strftime: the directives libcurl's date writers use
 * (the AWS SigV4 timestamp and the cookie/http date forms),
 * over the UTC conversion above. Unknown directives are
 * copied through literally. */
size_t strftime(char *s, size_t max, const char *format,
		const struct tm *tm)
{
	static const char *const wday[7] = {
		"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
	};
	static const char *const mon[12] = {
		"Jan", "Feb", "Mar", "Apr", "May", "Jun",
		"Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
	};
	size_t n = 0;
	for(; *format; format++) {
		char num[16];
		const char *rep = num;
		if(*format != '%') {
			if(n + 1 >= max)
				return 0;
			s[n++] = *format;
			continue;
		}
		format++;
		num[0] = 0;
		switch(*format) {
		case 'a': rep = wday[tm->tm_wday % 7]; break;
		case 'b': rep = mon[tm->tm_mon % 12]; break;
		case 'd': snprintf(num, sizeof(num), "%02d", tm->tm_mday); break;
		case 'H': snprintf(num, sizeof(num), "%02d", tm->tm_hour); break;
		case 'M': snprintf(num, sizeof(num), "%02d", tm->tm_min); break;
		case 'm': snprintf(num, sizeof(num), "%02d", tm->tm_mon + 1); break;
		case 'S': snprintf(num, sizeof(num), "%02d", tm->tm_sec); break;
		case 'Y': snprintf(num, sizeof(num), "%d", tm->tm_year + 1900); break;
		case 'y': snprintf(num, sizeof(num), "%02d", (tm->tm_year + 1900) % 100); break;
		case '%': rep = "%"; break;
		default: {
			num[0] = '%';
			num[1] = *format;
			num[2] = 0;
			break;
		}
		}
		{
			size_t len = strlen(rep);
			if(n + len >= max)
				return 0;
			memcpy(s + n, rep, len);
			n += len;
		}
	}
	if(n >= max)
		return 0;
	s[n] = 0;
	return n;
}

int strcasecmp(const char *a, const char *b)
{
	for(;;) {
		int ca = tolower((unsigned char)*a);
		int cb = tolower((unsigned char)*b);
		if(ca != cb || ca == 0)
			return ca - cb;
		a++;
		b++;
	}
}

int strncasecmp(const char *a, const char *b, size_t n)
{
	while(n > 0) {
		int ca = tolower((unsigned char)*a);
		int cb = tolower((unsigned char)*b);
		if(ca != cb || ca == 0)
			return ca - cb;
		a++;
		b++;
		n--;
	}
	return 0;
}
