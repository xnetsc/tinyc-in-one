/*
 * timeutil.c - time entry points the headers declare
 * but msvcrt.dll does not export, for the win32 target.
 * The _get_ timezone getters read the runtime's own
 * timezone data, which the DLL does export (_timezone,
 * _daylight, _dstbias and the _tzname strings), with
 * the validation contract the _get_ forms specify.
 * localtime_r copies the runtime's localtime result
 * into the caller's structure.  gettimeofday and its
 * mingw_gettimeofday spelling convert the system time
 * that kernel32.dll exports (GetSystemTimeAsFileTime,
 * in 100ns units since 1601) to the Unix epoch form,
 * with the timezone bias from GetTimeZoneInformation.
 * build.sh compiles this file with the win32 cross
 * compiler and merges the object into libtcc1.a, which
 * every program links.
 */
#include <time.h>
#include <errno.h>
#include <string.h>
#include <windows.h>

void __cdecl _invalid_parameter(const wchar_t *, const wchar_t *,
    const wchar_t *, unsigned int, uintptr_t);

errno_t __cdecl _get_daylight(int *_Daylight)
{
    if (_Daylight == NULL) {
        _invalid_parameter(L"", L"", L"", 0, 0);
        return EINVAL;
    }
    *_Daylight = _daylight;
    return 0;
}

errno_t __cdecl _get_dstbias(long *_DaylightSavingsBias)
{
    if (_DaylightSavingsBias == NULL) {
        _invalid_parameter(L"", L"", L"", 0, 0);
        return EINVAL;
    }
    *_DaylightSavingsBias = _dstbias;
    return 0;
}

errno_t __cdecl _get_timezone(long *_Timezone)
{
    if (_Timezone == NULL) {
        _invalid_parameter(L"", L"", L"", 0, 0);
        return EINVAL;
    }
    *_Timezone = _timezone;
    return 0;
}

errno_t __cdecl _get_tzname(size_t *_ReturnValue, char *_Buffer,
    size_t _SizeInBytes, int _Index)
{
    const char *name;
    size_t needed;

    if (_Index < 0 || _Index > 1) {
        _invalid_parameter(L"", L"", L"", 0, 0);
        return EINVAL;
    }
    name = _tzname[_Index];
    needed = strlen(name) + 1;
    if (_ReturnValue != NULL)
        *_ReturnValue = needed;
    if (_Buffer == NULL || _SizeInBytes == 0) {
        _invalid_parameter(L"", L"", L"", 0, 0);
        return EINVAL;
    }
    if (_SizeInBytes < needed) {
        _Buffer[0] = '\0';
        return ERANGE;
    }
    memcpy(_Buffer, name, needed);
    return 0;
}

struct tm *__cdecl localtime_r(const time_t *_Time, struct tm *_Tm)
{
    struct tm *result = localtime(_Time);
    if (result == NULL)
        return NULL;
    *_Tm = *result;
    return _Tm;
}

int __cdecl mingw_gettimeofday(struct timeval *p, struct timezone *z)
{
    FILETIME ft;
    unsigned __int64 ticks;

    GetSystemTimeAsFileTime(&ft);
    ticks = ((unsigned __int64) ft.dwHighDateTime << 32)
        | ft.dwLowDateTime;
    /* 100ns units since 1601-01-01 to seconds and
     * microseconds since 1970-01-01. */
    ticks -= 116444736000000000ULL;
    if (p != NULL) {
        p->tv_sec = (long) (ticks / 10000000);
        p->tv_usec = (long) ((ticks % 10000000) / 10);
    }
    if (z != NULL) {
        TIME_ZONE_INFORMATION tzi;
        DWORD state = GetTimeZoneInformation(&tzi);
        long bias = tzi.Bias;
        if (state == TIME_ZONE_ID_DAYLIGHT)
            bias += tzi.DaylightBias;
        else if (state == TIME_ZONE_ID_STANDARD)
            bias += tzi.StandardBias;
        z->tz_minuteswest = (int) bias;
        z->tz_dsttime = (state == TIME_ZONE_ID_DAYLIGHT) ? 1 : 0;
    }
    return 0;
}

int __cdecl gettimeofday(struct timeval *p, struct timezone *z)
{
    return mingw_gettimeofday(p, z);
}
