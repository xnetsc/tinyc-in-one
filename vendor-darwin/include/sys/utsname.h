/* sys/utsname.h - system name, Darwin.
 *
 * Written for this package from the POSIX requirements and
 * Darwin's published layout: five 256-byte fields (_SYS_NAMELEN),
 * 1280 bytes in all.
 */

#ifndef _TINYC_DARWIN_SYS_UTSNAME_H
#define _TINYC_DARWIN_SYS_UTSNAME_H

#define _SYS_NAMELEN 256

struct utsname {
	char sysname[_SYS_NAMELEN];
	char nodename[_SYS_NAMELEN];
	char release[_SYS_NAMELEN];
	char version[_SYS_NAMELEN];
	char machine[_SYS_NAMELEN];
};

int uname(struct utsname *name);

#endif /* _TINYC_DARWIN_SYS_UTSNAME_H */
