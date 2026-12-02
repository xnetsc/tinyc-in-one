#if defined(__wasm__) || defined(__wasm32__)

#ifndef _SCHED_H
#define _SCHED_H

/* Scheduling.  The face below is the POSIX <sched.h> the
   native targets ship — the same functions, policy values and
   priority ranges — over the one process this runtime has.
   The functions are provided by the host process layer as env
   imports, like the pthread surface in <pthread.h>, and the
   error discipline is the scheduling API's own: a failing call
   returns -1 and records the code in the guest errno.
 *
 * The process facts the answers rest on: there is exactly one
   process and one scheduling domain.  Its policy is SCHED_OTHER
   and its priority is 0, and no call can change either — the
   tiers (Web Workers under the browser's scheduling, or the
   cooperative rotation) have no priority scheduler to set.
   A pid of 0 names the process, as POSIX provides; any other
   pid names a process that does not exist here (ESRCH), and a
   negative pid is invalid (EINVAL), exactly as on a native
   system.  sched_yield is the one call with an effect: it is
   the yield the thread layer already supplies.
 *
 * The CPU affinity family is data and one query.  cpu_set_t
 * and the CPU_* operations are pure computation over guest
 * memory and are given in full.  sched_getaffinity reports
 * the processors the process may run on, which is every
 * logical processor the host reports.  sched_setaffinity
 * validates its arguments with the same outcomes as the
 * native call and then fails with ENOSYS: neither tier has a
 * facility that could pin a thread to a processor, so no
 * mask is ever recorded as applied. */

#include <stddef.h>
#include <stdlib.h>
#include <sys/types.h>

#ifndef _TINYC_TIMESPEC_DEFINED
#define _TINYC_TIMESPEC_DEFINED
struct timespec {
	long tv_sec;
	long tv_nsec;
};
#endif

struct sched_param {
	int sched_priority;
};

/* Policy values, the numbering the native headers agree on. */
#define SCHED_OTHER	0
#define SCHED_FIFO	1
#define SCHED_RR	2
#define SCHED_BATCH	3
#define SCHED_IDLE	5
#define SCHED_DEADLINE	6

int sched_yield(void);
int sched_get_priority_max(int policy);
int sched_get_priority_min(int policy);
int sched_getscheduler(pid_t pid);
int sched_setscheduler(pid_t pid, int policy,
		       const struct sched_param *param);
int sched_getparam(pid_t pid, struct sched_param *param);
int sched_setparam(pid_t pid, const struct sched_param *param);
int sched_rr_get_interval(pid_t pid, struct timespec *interval);

/* CPU affinity.  A set holds CPU_SETSIZE bits, one per
   processor, in words of the target's unsigned long; the _S
   forms take the set's size in bytes and confine their effect
   to it, as the native forms do.  Out-of-range processors are
   ignored by the mutators and read as clear by the queries. */
typedef struct {
	unsigned long __bits[1024 / (8 * sizeof(unsigned long))];
} cpu_set_t;

#define CPU_SETSIZE	1024

static __inline__ void __tinyc_cpu_zero(size_t setsize, cpu_set_t *set) {
	size_t i, imax = setsize / sizeof(unsigned long);
	for (i = 0; i < imax; i++) set->__bits[i] = 0;
}
static __inline__ void __tinyc_cpu_set(int cpu, size_t setsize,
				       cpu_set_t *set) {
	if (cpu >= 0 && (size_t)cpu / 8 < setsize)
		set->__bits[cpu / (8 * sizeof(unsigned long))] |=
			(unsigned long)1 << (cpu % (8 * sizeof(unsigned long)));
}
static __inline__ void __tinyc_cpu_clr(int cpu, size_t setsize,
				       cpu_set_t *set) {
	if (cpu >= 0 && (size_t)cpu / 8 < setsize)
		set->__bits[cpu / (8 * sizeof(unsigned long))] &=
			~((unsigned long)1 << (cpu % (8 * sizeof(unsigned long))));
}
static __inline__ int __tinyc_cpu_isset(int cpu, size_t setsize,
					const cpu_set_t *set) {
	if (cpu < 0 || (size_t)cpu / 8 >= setsize) return 0;
	return (set->__bits[cpu / (8 * sizeof(unsigned long))] &
		((unsigned long)1 << (cpu % (8 * sizeof(unsigned long))))) != 0;
}
static __inline__ int __tinyc_cpu_count(size_t setsize,
					const cpu_set_t *set) {
	size_t i, imax = setsize / sizeof(unsigned long);
	int count = 0;
	for (i = 0; i < imax; i++) {
		unsigned long word = set->__bits[i];
		while (word) { count += (int)(word & 1); word >>= 1; }
	}
	return count;
}
static __inline__ int __tinyc_cpu_equal(size_t setsize,
					const cpu_set_t *set1,
					const cpu_set_t *set2) {
	size_t i, imax = setsize / sizeof(unsigned long);
	for (i = 0; i < imax; i++)
		if (set1->__bits[i] != set2->__bits[i]) return 0;
	return 1;
}
static __inline__ void __tinyc_cpu_op(size_t setsize, cpu_set_t *dest,
				      const cpu_set_t *src1,
				      const cpu_set_t *src2, int op) {
	size_t i, imax = setsize / sizeof(unsigned long);
	for (i = 0; i < imax; i++) {
		if (op == 0) dest->__bits[i] = src1->__bits[i] & src2->__bits[i];
		else if (op == 1) dest->__bits[i] = src1->__bits[i] | src2->__bits[i];
		else dest->__bits[i] = src1->__bits[i] ^ src2->__bits[i];
	}
}

#define CPU_ZERO_S(setsize, set)	__tinyc_cpu_zero(setsize, set)
#define CPU_ZERO(set)		CPU_ZERO_S(sizeof(cpu_set_t), set)
#define CPU_SET_S(cpu, setsize, set)	__tinyc_cpu_set(cpu, setsize, set)
#define CPU_SET(cpu, set)	CPU_SET_S(cpu, sizeof(cpu_set_t), set)
#define CPU_CLR_S(cpu, setsize, set)	__tinyc_cpu_clr(cpu, setsize, set)
#define CPU_CLR(cpu, set)	CPU_CLR_S(cpu, sizeof(cpu_set_t), set)
#define CPU_ISSET_S(cpu, setsize, set)	__tinyc_cpu_isset(cpu, setsize, set)
#define CPU_ISSET(cpu, set)	CPU_ISSET_S(cpu, sizeof(cpu_set_t), set)
#define CPU_COUNT_S(setsize, set)	__tinyc_cpu_count(setsize, set)
#define CPU_COUNT(set)		CPU_COUNT_S(sizeof(cpu_set_t), set)
#define CPU_EQUAL_S(setsize, set1, set2) \
	__tinyc_cpu_equal(setsize, set1, set2)
#define CPU_EQUAL(set1, set2)	CPU_EQUAL_S(sizeof(cpu_set_t), set1, set2)
#define CPU_AND_S(setsize, dest, src1, src2) \
	__tinyc_cpu_op(setsize, dest, src1, src2, 0)
#define CPU_AND(dest, src1, src2) \
	CPU_AND_S(sizeof(cpu_set_t), dest, src1, src2)
#define CPU_OR_S(setsize, dest, src1, src2) \
	__tinyc_cpu_op(setsize, dest, src1, src2, 1)
#define CPU_OR(dest, src1, src2) \
	CPU_OR_S(sizeof(cpu_set_t), dest, src1, src2)
#define CPU_XOR_S(setsize, dest, src1, src2) \
	__tinyc_cpu_op(setsize, dest, src1, src2, 2)
#define CPU_XOR(dest, src1, src2) \
	CPU_XOR_S(sizeof(cpu_set_t), dest, src1, src2)

#define CPU_ALLOC_SIZE(count) \
	(((count) + 8 * sizeof(unsigned long) - 1) / \
	 (8 * sizeof(unsigned long)) * sizeof(unsigned long))
static __inline__ cpu_set_t *__tinyc_cpu_alloc(size_t count) {
	return (cpu_set_t *)malloc(CPU_ALLOC_SIZE(count));
}
static __inline__ void __tinyc_cpu_free(cpu_set_t *set) {
	free(set);
}
#define CPU_ALLOC(count)	__tinyc_cpu_alloc(count)
#define CPU_FREE(set)		__tinyc_cpu_free(set)

int sched_getaffinity(pid_t pid, size_t cpusetsize, cpu_set_t *set);
int sched_setaffinity(pid_t pid, size_t cpusetsize,
		      const cpu_set_t *set);

#endif /* _SCHED_H */

#else

/* This header ships in the wasm target's include set.  For any
   other target the system's own sched.h is the right one. */
#include_next <sched.h>

#endif
