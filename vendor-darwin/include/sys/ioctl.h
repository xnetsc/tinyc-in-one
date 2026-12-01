/* sys/ioctl.h - device control, Darwin.
 *
 * Written for this package from the layout the Darwin headers
 * publish: the tty command set, the generic encoding and the
 * file commands are pulled together here, with the legacy
 * ttysize structure and its aliases for TIOCGWINSZ/TIOCSWINSZ.
 * The socket command set is not part of this header set (the
 * network interface structures it operates on are outside the
 * bundled surface).
 */

#ifndef _TINYC_DARWIN_SYS_IOCTL_H
#define _TINYC_DARWIN_SYS_IOCTL_H

#include <sys/ttycom.h>
#include <sys/ioccom.h>
#include <sys/filio.h>

struct ttysize {
	unsigned short ts_lines;
	unsigned short ts_cols;
	unsigned short ts_xxx;
	unsigned short ts_yyy;
};

#define TIOCGSIZE TIOCGWINSZ
#define TIOCSSIZE TIOCSWINSZ

int ioctl(int fd, unsigned long request, ...);

#endif /* _TINYC_DARWIN_SYS_IOCTL_H */
