/* sys/spawn.h - posix_spawn attribute flags, Darwin.
 *
 * Written for this package from the flag assignments the
 * Darwin headers publish: the four POSIX flags, then the
 * platform's own (SETEXEC, START_SUSPENDED, SETSID and
 * CLOEXEC_DEFAULT) and the resource-starvation actions.
 */

#ifndef _TINYC_DARWIN_SYS_SPAWN_H
#define _TINYC_DARWIN_SYS_SPAWN_H

#define POSIX_SPAWN_RESETIDS 0x0001
#define POSIX_SPAWN_SETPGROUP 0x0002
#define POSIX_SPAWN_SETSIGDEF 0x0004
#define POSIX_SPAWN_SETSIGMASK 0x0008

#define POSIX_SPAWN_SETEXEC 0x0040
#define POSIX_SPAWN_START_SUSPENDED 0x0080
#define POSIX_SPAWN_SETSID 0x0400
#define POSIX_SPAWN_CLOEXEC_DEFAULT 0x4000

#define POSIX_SPAWN_PCONTROL_NONE 0x0000
#define POSIX_SPAWN_PCONTROL_THROTTLE 0x0001
#define POSIX_SPAWN_PCONTROL_SUSPEND 0x0002
#define POSIX_SPAWN_PCONTROL_KILL 0x0003

#endif /* _TINYC_DARWIN_SYS_SPAWN_H */
