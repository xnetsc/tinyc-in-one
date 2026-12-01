/* sys/filio.h - file descriptor ioctl commands, Darwin.
 *
 * Written for this package from the ioctl assignments the
 * Darwin headers publish: the group 'f' commands encoded with
 * the <sys/ioccom.h> scheme.
 */

#ifndef _TINYC_DARWIN_SYS_FILIO_H
#define _TINYC_DARWIN_SYS_FILIO_H

#include <sys/ioccom.h>

#define FIOCLEX _IO('f', 1)
#define FIONCLEX _IO('f', 2)
#define FIONREAD _IOR('f', 127, int)
#define FIONBIO _IOW('f', 126, int)
#define FIOASYNC _IOW('f', 125, int)
#define FIOSETOWN _IOW('f', 124, int)
#define FIOGETOWN _IOR('f', 123, int)
#define FIODTYPE _IOR('f', 122, int)

#endif /* _TINYC_DARWIN_SYS_FILIO_H */
