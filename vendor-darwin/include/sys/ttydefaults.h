/* sys/ttydefaults.h - default terminal state, Darwin.
 *
 * Written for this package from the defaults the Darwin
 * headers publish: the flag words a terminal starts with on
 * first open and the default control characters.  Defining
 * TTYDEFCHARS before the inclusion also materialises the
 * ttydefchars array, as on the platform.
 */

#ifndef _TINYC_DARWIN_SYS_TTYDEFAULTS_H
#define _TINYC_DARWIN_SYS_TTYDEFAULTS_H

#include <sys/termios.h>

#define TTYDEF_IFLAG (BRKINT | ICRNL | IMAXBEL | IXON | IXANY)
#define TTYDEF_OFLAG (OPOST | ONLCR)
#define TTYDEF_LFLAG (ECHO | ICANON | ISIG | IEXTEN | ECHOE | ECHOKE | ECHOCTL)
#define TTYDEF_CFLAG (CREAD | CS8 | HUPCL)
#define TTYDEF_SPEED (B9600)

#define CTRL(x) ((x) & 037)
#define CEOF CTRL('d')
#define CEOL 0xff
#define CERASE 0177
#define CINTR CTRL('c')
#define CSTATUS CTRL('t')
#define CKILL CTRL('u')
#define CMIN 1
#define CQUIT 034
#define CSUSP CTRL('z')
#define CTIME 0
#define CDSUSP CTRL('y')
#define CSTART CTRL('q')
#define CSTOP CTRL('s')
#define CLNEXT CTRL('v')
#define CDISCARD CTRL('o')
#define CWERASE CTRL('w')
#define CREPRINT CTRL('r')
#define CEOT CEOF
#define CBRK CEOL
#define CRPRNT CREPRINT
#define CFLUSH CDISCARD

#ifdef TTYDEFCHARS
static cc_t ttydefchars[NCCS] = {
	CEOF, CEOL, CEOL, CERASE, CWERASE, CKILL, CREPRINT,
	_POSIX_VDISABLE, CINTR, CQUIT, CSUSP, CDSUSP, CSTART, CSTOP, CLNEXT,
	CDISCARD, CMIN, CTIME, CSTATUS, _POSIX_VDISABLE
};
#undef TTYDEFCHARS
#endif

#endif /* _TINYC_DARWIN_SYS_TTYDEFAULTS_H */
