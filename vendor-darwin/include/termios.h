/* termios.h - terminal control, Darwin.
 *
 * Written for this package from the POSIX termios requirements
 * and Darwin's published layout: the whole surface lives in
 * <sys/termios.h>, and this header adds the one call the
 * platform declares here, tcgetsid.
 */

#ifndef _TINYC_DARWIN_TERMIOS_H
#define _TINYC_DARWIN_TERMIOS_H

#include <sys/termios.h>

pid_t tcgetsid(int fd);

#endif /* _TINYC_DARWIN_TERMIOS_H */
