/* semaphore.h - POSIX semaphores, Darwin.
 *
 * Written for this package from the POSIX semaphore
 * requirements: the surface lives in <sys/semaphore.h>, and
 * this header adds <fcntl.h>, whose O_CREAT the sem_open
 * call needs.
 */

#ifndef _TINYC_DARWIN_SEMAPHORE_H
#define _TINYC_DARWIN_SEMAPHORE_H

#include <sys/semaphore.h>
#include <fcntl.h>

#endif /* _TINYC_DARWIN_SEMAPHORE_H */
