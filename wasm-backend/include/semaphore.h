#if defined(__wasm__) || defined(__wasm32__)

#ifndef _SEMAPHORE_H
#define _SEMAPHORE_H

/* Counting semaphores.  In the tinyc-web process model these
   functions are provided by the host process layer as env
   imports, like the pthread surface in <pthread.h>; the object
   layout below is the process ABI's own.  A process runs in one
   of two tiers — real (one Web Worker per thread over a shared
   memory) or simulated (cooperative virtual threads) — and the
   guest-visible surface is identical in both.
 *
 * The error discipline is the semaphore API's own, not the
 * pthread one: a failing call returns -1 (sem_open returns
 * SEM_FAILED) and records the code in the guest errno, through
 * the same cell every other shim failure uses.  There is no
 * signal model in this process, so sem_wait never fails with
 * EINTR.
 *
 * Named semaphores (sem_open and family) live in a namespace
 * the process itself owns: a name denotes the same semaphore
 * for every thread of the process, for exactly as long as
 * POSIX's close/unlink rules say, and it cannot denote
 * anything outside the process — the process is the only
 * namespace there is. */

#ifndef _TINYC_TIMESPEC_DEFINED
#define _TINYC_TIMESPEC_DEFINED
struct timespec {
	long tv_sec;
	long tv_nsec;
};
#endif

/* value: the count, never negative; the word waits sleep on.
   waiters: the number of threads blocked in sem_wait /
   sem_timedwait.  pshared: the pshared argument of sem_init,
   stored as given — the object lives in the process's memory,
   which is the only sharing scope this process has.
   state: 0 live, -1 after sem_destroy. */
typedef struct {
	int value;
	int waiters;
	int pshared;
	int state;
} sem_t;

#define SEM_FAILED	((sem_t *)-1)
#define SEM_VALUE_MAX	2147483647

/* The oflag bits sem_open reads.  POSIX takes them from
   <fcntl.h>; this sysroot's <fcntl.h> serves the bundled
   libraries rather than the guest surface, so the bits are
   defined here, guarded, with the values the ABI fixes. */
#ifndef O_CREAT
#define O_CREAT	0100
#endif
#ifndef O_EXCL
#define O_EXCL	0200
#endif

int sem_init(sem_t *sem, int pshared, unsigned int value);
int sem_destroy(sem_t *sem);
int sem_wait(sem_t *sem);
int sem_trywait(sem_t *sem);
int sem_timedwait(sem_t *sem, const struct timespec *abstime);
int sem_post(sem_t *sem);
int sem_getvalue(sem_t *sem, int *sval);

sem_t *sem_open(const char *name, int oflag, ...);
int sem_close(sem_t *sem);
int sem_unlink(const char *name);

#endif /* _SEMAPHORE_H */

#else

/* This header ships in the wasm target's include set.  For any
   other target the system's own semaphore.h is the right one. */
#include_next <semaphore.h>

#endif
