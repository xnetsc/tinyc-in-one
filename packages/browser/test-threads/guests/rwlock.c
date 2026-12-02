/* Read-write locks (design §6.8): four readers hold the lock
 * at once (proven by a barrier that only trips when all four
 * are inside), a writer excludes both modes for try and timed
 * acquisitions from another thread, a non-owner write unlock
 * is EPERM, a counter under write holds stays exact while
 * readers watch it never go backwards, and the destroy
 * discipline matches the mutex family's. */
#include "common.h"
#include <time.h>

static struct timespec deadline_ms(long ms) {
  struct timespec ts;
  timespec_get(&ts, TIME_UTC);
  ts.tv_sec += ms / 1000;
  ts.tv_nsec += (ms % 1000) * 1000000L;
  if (ts.tv_nsec >= 1000000000L) { ts.tv_sec += 1; ts.tv_nsec -= 1000000000L; }
  return ts;
}

static pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
static pthread_barrier_t rdbar;
static pthread_mutex_t count_mutex = PTHREAD_MUTEX_INITIALIZER;
static int inside, max_inside;

static void *reader(void *arg) {
  (void)arg;
  pthread_rwlock_rdlock(&rw);
  pthread_mutex_lock(&count_mutex);
  inside++;
  if (inside > max_inside) max_inside = inside;
  pthread_mutex_unlock(&count_mutex);
  pthread_barrier_wait(&rdbar);
  pthread_mutex_lock(&count_mutex);
  inside--;
  pthread_mutex_unlock(&count_mutex);
  pthread_rwlock_unlock(&rw);
  return 0;
}

/* while main holds the write lock, the prober is refused */
static int flagLocked, flagProbed;
static int probe_try_rd, probe_try_wr, probe_timed_rd, probe_timed_wr;
static void *prober(void *arg) {
  (void)arg;
  wait_flag(&flagLocked, 1);
  probe_try_rd = pthread_rwlock_tryrdlock(&rw);
  probe_try_wr = pthread_rwlock_trywrlock(&rw);
  struct timespec dl = deadline_ms(150);
  probe_timed_rd = pthread_rwlock_timedrdlock(&rw, &dl);
  dl = deadline_ms(150);
  probe_timed_wr = pthread_rwlock_timedwrlock(&rw, &dl);
  set_flag(&flagProbed, 1);
  return 0;
}

/* the holder for the non-owner unlock check */
static int flagHeld, flagRelease;
static void *holder(void *arg) {
  (void)arg;
  pthread_rwlock_wrlock(&rw);
  set_flag(&flagHeld, 1);
  wait_flag(&flagRelease, 1);
  pthread_rwlock_unlock(&rw);
  return 0;
}

/* an exact counter under write holds, watched by readers */
static pthread_rwlock_t data_rw = PTHREAD_RWLOCK_INITIALIZER;
static int data, read_bad;
static void *bump(void *arg) {
  (void)arg;
  for (int i = 0; i < 100; i++) {
    pthread_rwlock_wrlock(&data_rw);
    data++;
    pthread_rwlock_unlock(&data_rw);
  }
  return 0;
}
static void *checker(void *arg) {
  (void)arg;
  int last = 0;
  for (int i = 0; i < 200; i++) {
    pthread_rwlock_rdlock(&data_rw);
    int v = data;
    pthread_rwlock_unlock(&data_rw);
    if (v < last) read_bad = 1;
    last = v;
  }
  return 0;
}

int main(void) {
  int fails = 0;
  pthread_t th[4];

  /* read sharing */
  pthread_barrier_init(&rdbar, 0, 4);
  for (long i = 0; i < 4; i++) pthread_create(&th[i], 0, reader, (void *)i);
  for (int i = 0; i < 4; i++) pthread_join(th[i], 0);
  if (max_inside != 4) fails++;
  pthread_barrier_destroy(&rdbar);
  report("rwlock_share", max_inside, 0, 0, 0);

  /* write exclusion, observed from another thread */
  pthread_t probe;
  pthread_create(&probe, 0, prober, 0);
  if (pthread_rwlock_wrlock(&rw) != 0) fails++;
  set_flag(&flagLocked, 1);
  wait_flag(&flagProbed, 1);
  if (pthread_rwlock_unlock(&rw) != 0) fails++;
  pthread_join(probe, 0);
  if (probe_try_rd != EBUSY || probe_try_wr != EBUSY) fails++;
  if (probe_timed_rd != ETIMEDOUT || probe_timed_wr != ETIMEDOUT) fails++;
  report("rwlock_excl", probe_try_rd, probe_try_wr,
         probe_timed_rd, probe_timed_wr);

  /* an unlock by a thread that does not hold the write lock */
  pthread_t hold;
  pthread_create(&hold, 0, holder, 0);
  wait_flag(&flagHeld, 1);
  int nonowner = pthread_rwlock_unlock(&rw);
  if (nonowner != EPERM) fails++;
  set_flag(&flagRelease, 1);
  pthread_join(hold, 0);

  /* counter under write holds, readers watching */
  pthread_t rd[2];
  for (long i = 0; i < 4; i++) pthread_create(&th[i], 0, bump, (void *)i);
  for (long i = 0; i < 2; i++) pthread_create(&rd[i], 0, checker, (void *)i);
  for (int i = 0; i < 4; i++) pthread_join(th[i], 0);
  for (int i = 0; i < 2; i++) pthread_join(rd[i], 0);
  if (data != 400 || read_bad) fails++;

  /* destroy discipline */
  if (pthread_rwlock_wrlock(&rw) != 0) fails++;
  int destroyHeld = pthread_rwlock_destroy(&rw);
  if (destroyHeld != EBUSY) fails++;
  if (pthread_rwlock_unlock(&rw) != 0) fails++;
  if (pthread_rwlock_destroy(&rw) != 0) fails++;
  int useDestroyed = pthread_rwlock_rdlock(&rw);
  if (useDestroyed != EINVAL) fails++;
  report("rwlock_misc", nonowner, data, destroyHeld, useDestroyed);

  return fails ? 2 : 0;
}
