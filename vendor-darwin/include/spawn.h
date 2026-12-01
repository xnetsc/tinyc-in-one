/* spawn.h - process spawn, Darwin.
 *
 * Written for this package from the POSIX posix_spawn
 * requirements and Darwin's published form: the attribute
 * and file-action objects are opaque pointers (void *) on
 * this platform, the flag values live in <sys/spawn.h>, and
 * the platform also carries the addchdir_np/addfchdir_np and
 * addinherit_np file actions.  The Mach-port attribute
 * extensions are not declared (the Mach types are outside
 * this header set).
 */

#ifndef _TINYC_DARWIN_SPAWN_H
#define _TINYC_DARWIN_SPAWN_H

#include <sys/types.h>
#include <sys/spawn.h>
#include <signal.h>

typedef void *posix_spawnattr_t;
typedef void *posix_spawn_file_actions_t;

int posix_spawn(pid_t *pid, const char *path,
	const posix_spawn_file_actions_t *file_actions,
	const posix_spawnattr_t *attrp,
	char *const argv[], char *const envp[]);
int posix_spawnp(pid_t *pid, const char *file,
	const posix_spawn_file_actions_t *file_actions,
	const posix_spawnattr_t *attrp,
	char *const argv[], char *const envp[]);

int posix_spawn_file_actions_init(posix_spawn_file_actions_t *file_actions);
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *file_actions);
int posix_spawn_file_actions_addopen(posix_spawn_file_actions_t *file_actions,
	int fd, const char *path, int oflag, mode_t mode);
int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *file_actions,
	int fd);
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *file_actions,
	int fd, int newfd);
int posix_spawn_file_actions_addchdir_np(
	posix_spawn_file_actions_t *file_actions, const char *path);
int posix_spawn_file_actions_addfchdir_np(
	posix_spawn_file_actions_t *file_actions, int fd);
int posix_spawn_file_actions_addinherit_np(
	posix_spawn_file_actions_t *file_actions, int fd);

int posix_spawnattr_init(posix_spawnattr_t *attr);
int posix_spawnattr_destroy(posix_spawnattr_t *attr);
int posix_spawnattr_getsigdefault(const posix_spawnattr_t *attr,
	sigset_t *sigdefault);
int posix_spawnattr_setsigdefault(posix_spawnattr_t *attr,
	const sigset_t *sigdefault);
int posix_spawnattr_getflags(const posix_spawnattr_t *attr, short *flags);
int posix_spawnattr_setflags(posix_spawnattr_t *attr, short flags);
int posix_spawnattr_getpgroup(const posix_spawnattr_t *attr, pid_t *pgroup);
int posix_spawnattr_setpgroup(posix_spawnattr_t *attr, pid_t pgroup);
int posix_spawnattr_getsigmask(const posix_spawnattr_t *attr,
	sigset_t *sigmask);
int posix_spawnattr_setsigmask(posix_spawnattr_t *attr,
	const sigset_t *sigmask);

#endif /* _TINYC_DARWIN_SPAWN_H */
