/* tcc_flat_sys_types.h - the <sys/types.h> the flat library
 * build (build.sh's flatlib step) stages into its header
 * shadow as sys/types.h.
 *
 * Two type sets meet in the flat library's translation
 * units: the platform binding's (its unistd / sys/stat
 * declarations name off_t, ssize_t and mode_t) and the C
 * library headers' (their declarations take the rest of the
 * sys/types surface from <sys/types.h> - glibc's stdlib.h
 * includes it "we need int32_t"). Neither stock header can
 * serve both: the platform's carries only its three names,
 * and glibc's spells off_t as long where the platform's is
 * long long - the same representation, but a different type
 * spelling, and the two headers cannot both load.
 *
 * This bridge is the one <sys/types.h> of the flat library
 * build: it takes the __-prefixed types from glibc's
 * <bits/types.h> (which carries no public names of its own)
 * and spells the public set once, with the platform's
 * spellings for its three names (long long / long /
 * unsigned int - identical in size and signedness to
 * glibc's, so every declaration in the TU agrees on the
 * representation) and glibc's for the rest. */
#ifndef TCC_FLAT_SYS_TYPES_H
#define TCC_FLAT_SYS_TYPES_H

#include <stddef.h>
#include <bits/types.h>

/* the platform binding's three, in its own spellings */
typedef long long off_t;
typedef long ssize_t;
typedef unsigned int mode_t;

/* the rest of the usual <sys/types.h> surface, from the
 * C library's __ types */
typedef __u_char u_char;
typedef __u_short u_short;
typedef __u_int u_int;
typedef __u_long u_long;
typedef __quad_t quad_t;
typedef __u_quad_t u_quad_t;
typedef __fsid_t fsid_t;
typedef __loff_t loff_t;
typedef __ino_t ino_t;
typedef __ino64_t ino64_t;
typedef __dev_t dev_t;
typedef __gid_t gid_t;
typedef __nlink_t nlink_t;
typedef __uid_t uid_t;
typedef __off64_t off64_t;
typedef __pid_t pid_t;
typedef __id_t id_t;
typedef __daddr_t daddr_t;
typedef __caddr_t caddr_t;
typedef __key_t key_t;
typedef __useconds_t useconds_t;
typedef __suseconds_t suseconds_t;
typedef unsigned long int ulong;
typedef unsigned short int ushort;
typedef unsigned int uint;
typedef __uint8_t u_int8_t;
typedef __uint16_t u_int16_t;
typedef __uint32_t u_int32_t;
typedef __uint64_t u_int64_t;
typedef __int8_t int8_t;
typedef __int16_t int16_t;
typedef __int32_t int32_t;
typedef __int64_t int64_t;
typedef __blksize_t blksize_t;
typedef __blkcnt_t blkcnt_t;
typedef __blkcnt64_t blkcnt64_t;
typedef __fsblkcnt_t fsblkcnt_t;
typedef __fsblkcnt64_t fsblkcnt64_t;
typedef __fsfilcnt_t fsfilcnt_t;
typedef __fsfilcnt64_t fsfilcnt64_t;
typedef __socklen_t socklen_t;

/* Several C library headers spell a public name themselves
 * when its guard macro is unset (sys/mman.h spells off_t and
 * mode_t, fcntl.h mode_t, and so on). The bridge has spelled
 * them, so it sets the guards, in the form those headers
 * test. */
#define __off_t_defined 1
#define __off64_t_defined 1
#define __mode_t_defined 1
#define __ssize_t_defined 1
#define __ino_t_defined 1
#define __ino64_t_defined 1
#define __dev_t_defined 1
#define __gid_t_defined 1
#define __uid_t_defined 1
#define __nlink_t_defined 1
#define __pid_t_defined 1
#define __id_t_defined 1
#define __loff_t_defined 1
#define __key_t_defined 1
#define __suseconds_t_defined 1
#define __useconds_t_defined 1
#define __blksize_t_defined 1
#define __blkcnt_t_defined 1
#define __blkcnt64_t_defined 1
#define __socklen_t_defined 1
#define __daddr_t_defined 1
#define __caddr_t_defined 1
#define __fsid_t_defined 1

/* the clock types, with the guards glibc's own sys/types.h
 * sets so the bits/types/*.h headers do not spell them again */
#ifndef __time_t_defined
#define __time_t_defined 1
typedef __time_t time_t;
#endif
#ifndef __clock_t_defined
#define __clock_t_defined 1
typedef __clock_t clock_t;
#endif
#ifndef __clockid_t_defined
#define __clockid_t_defined 1
typedef __clockid_t clockid_t;
#endif
#ifndef __timer_t_defined
#define __timer_t_defined 1
typedef __timer_t timer_t;
#endif

#endif /* TCC_FLAT_SYS_TYPES_H */
