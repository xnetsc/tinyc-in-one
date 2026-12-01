/* fmtmsg.h - message display, Darwin.
 *
 * Written for this package from the POSIX fmtmsg requirements
 * and the BSD assignments the Darwin headers publish: the
 * classification bits combine a source class (MM_HARD and
 * friends) with a display class (MM_PRINT/MM_CONSOLE), the
 * severity levels run MM_NOSEV through MM_INFO, and the call
 * reports MM_OK/MM_NOTOK/MM_NOMSG/MM_NOCON.
 */

#ifndef _TINYC_DARWIN_FMTMSG_H
#define _TINYC_DARWIN_FMTMSG_H

#define MM_HARD 0x0001
#define MM_SOFT 0x0002
#define MM_FIRM 0x0004
#define MM_APPL 0x0008
#define MM_UTIL 0x0010
#define MM_OPSYS 0x0020
#define MM_RECOVER 0x0040
#define MM_NRECOV 0x0080
#define MM_PRINT 0x0100
#define MM_CONSOLE 0x0200

#define MM_NOSEV 0
#define MM_HALT 1
#define MM_ERROR 2
#define MM_WARNING 3
#define MM_INFO 4

#define MM_OK 0
#define MM_NOTOK (-1)
#define MM_NOMSG 1
#define MM_NOCON 2

#define MM_NULLLBL ((char *)0)
#define MM_NULLSEV 0
#define MM_NULLMC ((char *)0)
#define MM_NULLTXT ((char *)0)
#define MM_NULLACT ((char *)0)
#define MM_NULLTAG ((char *)0)

int fmtmsg(long classification, const char *label, int severity,
	const char *text, const char *action, const char *tag);

#endif /* _TINYC_DARWIN_FMTMSG_H */
