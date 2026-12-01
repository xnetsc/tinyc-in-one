/* pwd.h - password database, Darwin.
 *
 * Written for this package from the POSIX password
 * requirements and Darwin's published layout: struct passwd
 * carries the two time_t fields (pw_change after the ids,
 * pw_expire last) that the Linux layout does not have --
 * 72 bytes in all.  The platform's UUID-based lookups are
 * not declared (they need the uuid types, outside this
 * header set).
 */

#ifndef _TINYC_DARWIN_PWD_H
#define _TINYC_DARWIN_PWD_H

#include <sys/types.h>

#define _PATH_PWD "/etc"
#define _PATH_PASSWD "/etc/passwd"
#define _PASSWD "passwd"
#define _PATH_MASTERPASSWD "/etc/master.passwd"
#define _PATH_MASTERPASSWD_LOCK "/etc/ptmp"
#define _MASTERPASSWD "master.passwd"
#define _PATH_MP_DB "/etc/pwd.db"
#define _MP_DB "pwd.db"
#define _PATH_SMP_DB "/etc/spwd.db"
#define _SMP_DB "spwd.db"
#define _PATH_PWD_MKDB "/usr/sbin/pwd_mkdb"

struct passwd {
	char *pw_name;
	char *pw_passwd;
	uid_t pw_uid;
	gid_t pw_gid;
	time_t pw_change;
	char *pw_class;
	char *pw_gecos;
	char *pw_dir;
	char *pw_shell;
	time_t pw_expire;
};

struct passwd *getpwuid(uid_t uid);
struct passwd *getpwnam(const char *name);
int getpwuid_r(uid_t uid, struct passwd *pwd, char *buffer,
	size_t bufsize, struct passwd **result);
int getpwnam_r(const char *name, struct passwd *pwd, char *buffer,
	size_t bufsize, struct passwd **result);
struct passwd *getpwent(void);
void setpwent(void);
void endpwent(void);
int setpassent(int stayopen);
const char *user_from_uid(uid_t uid, int nouser);

#endif /* _TINYC_DARWIN_PWD_H */
