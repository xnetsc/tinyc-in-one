/* Scheduling (<sched.h>, design §6.10): the priority ranges
 * and the pid discipline of the native calls, the parameter
 * calls against the one policy the process has, the round-
 * robin interval, the CPU affinity algebra and query, and
 * sched_yield as a working yield between two threads. The
 * header is included before <pthread.h> (which common.h
 * pulls in and which also declares sched_yield): the two
 * declarations must coexist in either order. */
#include <sched.h>
#include "common.h"
#include <errno.h>

/* errno of a call that must fail: run it, keep the code. */
static int errno_of(int rc) { return rc == -1 ? errno : 0; }

static void *setter(void *arg) {
  (void)arg;
  set_flag((int *)arg, 1);
  return 0;
}

static int shared_counter;
static void *yield_worker(void *arg) {
  (void)arg;
  for (int i = 0; i < 5000; i++) {
    __atomic_add_fetch(&shared_counter, 1, __ATOMIC_SEQ_CST);
    sched_yield();
  }
  return 0;
}

int main(void) {
  struct sched_param param;
  struct timespec ts;
  cpu_set_t a, b, out;
  int rc, e1, e2;

  /* priority ranges: the native values, per policy */
  report("sched_prio",
         sched_get_priority_max(SCHED_OTHER),
         sched_get_priority_min(SCHED_OTHER),
         sched_get_priority_max(SCHED_FIFO),
         sched_get_priority_min(SCHED_FIFO));
  errno = 0;
  rc = sched_get_priority_max(99);
  e1 = errno_of(rc);
  errno = 0;
  rc = sched_get_priority_max(-1);
  e2 = errno_of(rc);
  report("sched_prio2",
         sched_get_priority_max(SCHED_RR),
         sched_get_priority_min(SCHED_RR), e1, e2);
  report("sched_prio3",
         sched_get_priority_max(SCHED_BATCH),
         sched_get_priority_max(SCHED_IDLE),
         sched_get_priority_max(SCHED_DEADLINE),
         sched_get_priority_min(SCHED_DEADLINE));

  /* the policy of the one process, and the pid discipline */
  errno = 0;
  rc = sched_getscheduler(999999);
  e1 = errno_of(rc);
  errno = 0;
  rc = sched_getscheduler(-1);
  e2 = errno_of(rc);
  param.sched_priority = 0;
  report("sched_policy", sched_getscheduler(0),
         sched_setscheduler(0, SCHED_OTHER, &param), e1, e2);

  /* setscheduler refusals: real-time is EPERM, an unknown
   * policy and a class the scheduler does not have are
   * EINVAL, another process is ESRCH */
  param.sched_priority = 1;
  errno = 0;
  rc = sched_setscheduler(0, SCHED_FIFO, &param);
  e1 = errno_of(rc);
  param.sched_priority = 0;
  errno = 0;
  rc = sched_setscheduler(0, 99, &param);
  e2 = errno_of(rc);
  report("sched_set", e1, e2, 0, 0);
  errno = 0;
  rc = sched_setscheduler(0, SCHED_BATCH, &param);
  e1 = errno_of(rc);
  errno = 0;
  rc = sched_setscheduler(999999, SCHED_OTHER, &param);
  e2 = errno_of(rc);
  report("sched_set2", e1, e2, 0, 0);

  /* parameters: priority 0 is the process's, in and out */
  param.sched_priority = 77;
  rc = sched_getparam(0, &param);
  {
    int got = param.sched_priority;
    param.sched_priority = 5;
    errno = 0;
    int rc2 = sched_setparam(0, &param);
    e1 = errno_of(rc2);
    errno = 0;
    rc2 = sched_getparam(999999, &param);
    e2 = errno_of(rc2);
    report("sched_param", rc, got, e1, e2);
    param.sched_priority = 0;
    report("sched_param2", sched_setparam(0, &param), 0, 0, 0);
  }

  /* null pointers are EFAULT, in the API's own discipline */
  errno = 0;
  rc = sched_getparam(0, 0);
  e1 = errno_of(rc);
  errno = 0;
  rc = sched_setscheduler(0, SCHED_OTHER, 0);
  e2 = errno_of(rc);
  report("sched_null", e1, e2, 0, 0);
  errno = 0;
  rc = sched_rr_get_interval(0, 0);
  e1 = errno_of(rc);
  errno = 0;
  rc = sched_getaffinity(0, sizeof(cpu_set_t), 0);
  e2 = errno_of(rc);
  report("sched_null2", e1, e2, 0, 0);

  /* the round-robin interval of the one policy is zero */
  ts.tv_sec = 9;
  ts.tv_nsec = 9;
  rc = sched_rr_get_interval(0, &ts);
  errno = 0;
  {
    int rc2 = sched_rr_get_interval(999999, &ts);
    report("sched_rr", rc, (int)ts.tv_sec, (int)ts.tv_nsec,
           errno_of(rc2));
  }

  /* affinity: the query reports the host's processors; the
   * setter validates like the native call, then ENOSYS */
  CPU_ZERO(&a);
  rc = sched_getaffinity(0, sizeof(a), &a);
  {
    int count = CPU_COUNT(&a);
    int first = CPU_ISSET(0, &a);
    CPU_ZERO(&b);
    CPU_SET(0, &b);
    errno = 0;
    int rc2 = sched_setaffinity(0, sizeof(b), &b);
    report("sched_aff", rc, count, first, errno_of(rc2));
  }
  CPU_ZERO(&b);
  errno = 0;
  rc = sched_setaffinity(0, sizeof(b), &b);
  e1 = errno_of(rc);
  CPU_SET(0, &b);
  errno = 0;
  rc = sched_setaffinity(0, 0, &b);
  e2 = errno_of(rc);
  report("sched_aff2", e1, e2, 0, 0);
  errno = 0;
  rc = sched_getaffinity(0, 0, &a);
  e1 = errno_of(rc);
  errno = 0;
  rc = sched_getaffinity(999999, sizeof(a), &a);
  e2 = errno_of(rc);
  report("sched_aff3", e1, e2, 0, 0);

  /* the CPU algebra, exact */
  CPU_ZERO(&a);
  CPU_SET(0, &a);
  CPU_SET(1, &a);
  CPU_SET(2, &a);
  CPU_SET(3, &a);
  CPU_ZERO(&b);
  CPU_SET(2, &b);
  CPU_SET(3, &b);
  CPU_SET(4, &b);
  CPU_AND(&out, &a, &b);
  {
    int and_count = CPU_COUNT(&out);
    CPU_OR(&out, &a, &b);
    int or_count = CPU_COUNT(&out);
    CPU_XOR(&out, &a, &b);
    report("sched_cpu", and_count, or_count, CPU_COUNT(&out),
           CPU_COUNT(&a));
  }
  CPU_CLR(1, &a);
  {
    int was = CPU_ISSET(1, &a);
    CPU_ZERO(&b);
    cpu_set_t *dyn = CPU_ALLOC(4);
    int dyn_count = -1;
    if (dyn) {
      /* a dynamic set is worked through the _S forms at
       * its allocated size, as the native contract is */
      CPU_ZERO_S(CPU_ALLOC_SIZE(4), dyn);
      CPU_SET_S(3, CPU_ALLOC_SIZE(4), dyn);
      dyn_count = CPU_COUNT_S(CPU_ALLOC_SIZE(4), dyn);
      CPU_FREE(dyn);
    }
    report("sched_cpu2", CPU_EQUAL(&a, &a), was, CPU_COUNT(&b),
           dyn_count);
  }
  /* the _S forms confine their effect to the given bytes */
  CPU_ZERO(&a);
  CPU_SET(0, &a);
  CPU_SET(40, &a);
  CPU_ZERO_S(4, &a);
  report("sched_cpu3", CPU_ISSET(0, &a), CPU_ISSET(40, &a),
         CPU_COUNT(&a), CPU_ISSET(1024, &a));
  {
    cpu_set_t x, y, z;
    CPU_ZERO(&x);
    CPU_SET(0, &x);
    CPU_SET(1, &x);
    CPU_ZERO(&y);
    CPU_SET(1, &y);
    CPU_SET(2, &y);
    CPU_AND_S(4, &z, &x, &y);
    int and_count = CPU_COUNT_S(4, &z);
    CPU_OR_S(4, &z, &x, &y);
    int or_count = CPU_COUNT_S(4, &z);
    CPU_XOR_S(4, &z, &x, &y);
    report("sched_cpu4", and_count, or_count, CPU_COUNT_S(4, &z),
           CPU_EQUAL_S(4, &x, &x));
    CPU_CLR_S(1, 4, &x);
    report("sched_cpu5", CPU_ISSET_S(1, 4, &x),
           CPU_ISSET_S(2, 4, &z), (int)CPU_ALLOC_SIZE(4),
           CPU_SETSIZE);
  }

  /* sched_yield: a flag set by another thread becomes
   * visible to a yielding wait (the simulated tier reaches
   * it only if the yield really rotates), and two yielding
   * workers count exactly */
  {
    static int flag;
    flag = 0;
    pthread_t th;
    int created = pthread_create(&th, NULL, setter, &flag) == 0;
    int yrc = sched_yield();
    if (created) {
      wait_flag(&flag, 1);
      pthread_join(th, NULL);
    }
    pthread_t w1, w2;
    shared_counter = 0;
    int ok = created &&
      pthread_create(&w1, NULL, yield_worker, 0) == 0 &&
      pthread_create(&w2, NULL, yield_worker, 0) == 0;
    if (ok) {
      pthread_join(w1, NULL);
      pthread_join(w2, NULL);
    }
    report("sched_yield", yrc, shared_counter, flag, ok ? 0 : 1);
  }
  return 0;
}
