/* sys/times.h - process times, Darwin.
 *
 * Written for this package from the POSIX requirements:
 * struct tms is four clock_t values (32 bytes), filled by
 * times().
 */

#ifndef _TINYC_DARWIN_SYS_TIMES_H
#define _TINYC_DARWIN_SYS_TIMES_H

#include <sys/types.h>

struct tms {
	clock_t tms_utime;
	clock_t tms_stime;
	clock_t tms_cutime;
	clock_t tms_cstime;
};

clock_t times(struct tms *buffer);

#endif /* _TINYC_DARWIN_SYS_TIMES_H */
