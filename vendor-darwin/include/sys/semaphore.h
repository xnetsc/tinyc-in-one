/* sys/semaphore.h - POSIX semaphores, Darwin.
 *
 * Written for this package from the POSIX semaphore
 * requirements and Darwin's published form: sem_t is an int
 * (a named semaphore handle is a sem_t *), SEM_FAILED is
 * (sem_t *)-1, SEM_VALUE_MAX is 32767, and the platform has
 * no sem_timedwait.  The surface lives in this header;
 * <semaphore.h> forwards to it.
 */

#ifndef _TINYC_DARWIN_SYS_SEMAPHORE_H
#define _TINYC_DARWIN_SYS_SEMAPHORE_H

typedef int sem_t;

#define SEM_VALUE_MAX 32767
#define SEM_FAILED ((sem_t *)-1)

int sem_close(sem_t *sem);
int sem_destroy(sem_t *sem);
int sem_getvalue(sem_t *sem, int *value);
int sem_init(sem_t *sem, int pshared, unsigned int value);
sem_t *sem_open(const char *name, int oflag, ...);
int sem_post(sem_t *sem);
int sem_trywait(sem_t *sem);
int sem_unlink(const char *name);
int sem_wait(sem_t *sem);

#endif /* _TINYC_DARWIN_SYS_SEMAPHORE_H */
