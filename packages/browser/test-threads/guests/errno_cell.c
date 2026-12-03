/* The error number is per-thread: each thread's shim set
 * keeps its own cell behind __errno_location, so a failure
 * recorded in a worker lands in the worker's cell, and neither
 * thread's stores disturb the other's number across a barrier.
 * The accessor is declared here directly, under the name
 * glibc publishes. */
#include "common.h"
#include <errno.h>
#include <sched.h>

extern int *__errno_location (void);

static pthread_barrier_t bar;
static int *main_cell;
static int w_initial, w_fail, w_after, w_distinct;

static void *worker(void *arg) {
  (void)arg;
  w_initial = errno;
  int rc = sched_get_priority_max(99);
  w_fail = (rc == -1) ? errno : -1;
  errno = 222;
  w_distinct = (__errno_location() != main_cell) ? 1 : 0;
  pthread_barrier_wait(&bar);
  w_after = errno;
  return 0;
}

int main(void) {
  int fails = 0;
  pthread_t th;
  main_cell = __errno_location();
  errno = 111;
  if (pthread_barrier_init(&bar, 0, 2) != 0) fails++;
  if (pthread_create(&th, 0, worker, 0) != 0) fails++;
  pthread_barrier_wait(&bar);
  int m_after = errno;
  if (pthread_join(th, 0) != 0) fails++;
  if (fails) return 2;
  report("errno_cell", w_initial, w_after, w_distinct, m_after);
  report("errno_tfail", w_fail, 0, 0, 0);
  return 0;
}
