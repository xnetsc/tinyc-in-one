/* grp.h - group database, Darwin.
 *
 * Written for this package from the POSIX group requirements
 * and Darwin's published layout: struct group is name,
 * password, gid and the member vector -- 32 bytes.  The
 * platform's UUID-based lookups are not declared (they need
 * the uuid types, outside this header set).
 */

#ifndef _TINYC_DARWIN_GRP_H
#define _TINYC_DARWIN_GRP_H

#include <sys/types.h>

#define _PATH_GROUP "/etc/group"

struct group {
	char *gr_name;
	char *gr_passwd;
	gid_t gr_gid;
	char **gr_mem;
};

struct group *getgrgid(gid_t gid);
struct group *getgrnam(const char *name);
int getgrgid_r(gid_t gid, struct group *grp, char *buffer,
	size_t bufsize, struct group **result);
int getgrnam_r(const char *name, struct group *grp, char *buffer,
	size_t bufsize, struct group **result);
struct group *getgrent(void);
void setgrent(void);
void endgrent(void);
int setgroupent(int stayopen);

#endif /* _TINYC_DARWIN_GRP_H */
