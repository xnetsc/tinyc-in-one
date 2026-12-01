/* ar.h - archive format, Darwin.
 *
 * Written for this package from the archive format the POSIX
 * specification and the Darwin headers publish: the magic
 * string and the 60-byte member header of ASCII fields.
 */

#ifndef _TINYC_DARWIN_AR_H
#define _TINYC_DARWIN_AR_H

#define ARMAG "!<arch>\n"
#define SARMAG 8
#define AR_EFMT1 "#1/"
#define ARFMAG "`\n"

struct ar_hdr {
	char ar_name[16];
	char ar_date[12];
	char ar_uid[6];
	char ar_gid[6];
	char ar_mode[8];
	char ar_size[10];
	char ar_fmag[2];
};

#endif /* _TINYC_DARWIN_AR_H */
