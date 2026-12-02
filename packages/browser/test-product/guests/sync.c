/* The synchronization family the wasm32 pthread and
 * semaphore surfaces declare, one measured line each: mutex,
 * condition variable, once, spinlock, thread-local storage,
 * semaphore, read-write lock and barrier. Every check prints
 * its own line; any failure makes the program exit nonzero,
 * so the final line is printed only when the whole family
 * held. */
#include <stdio.h>
#include <errno.h>
#include <pthread.h>
/* The semaphore / rwlock / barrier sections below exercise
 * the synchronization surface that arrived with
 * <semaphore.h>. The product builder also compiles this
 * guest against the previous package generation for the
 * byte-stability comparison; the guard keeps the source
 * compilable there, with the new sections absent. */
#if __has_include(<semaphore.h>)
#include <semaphore.h>
#define SYNC_PRIMS 1
#else
#define SYNC_PRIMS 0
#endif
/* The scheduling section exercises the surface that arrived
 * with <sched.h>, under the same generational guard: the old
 * package's sysroot has no such header and the section is
 * absent there. <pthread.h> above already declared
 * sched_yield; the header must redeclare it compatibly. */
#if __has_include(<sched.h>)
#include <sched.h>
#define SYNC_SCHED 1
#else
#define SYNC_SCHED 0
#endif

static int failures = 0;
static void report(const char *name, int ok) {
  printf("%s: %s\n", name, ok ? "ok" : "FAIL");
  if (!ok) failures++;
}

/* mutex: four workers bump a guarded counter */
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static int counter = 0;
static void *bump(void *arg) {
  (void)arg;
  for (int i = 0; i < 100; i++) {
    pthread_mutex_lock(&mutex);
    counter++;
    pthread_mutex_unlock(&mutex);
  }
  return NULL;
}

/* condition variable: main blocks until the signaler sets
 * the predicate and signals */
static pthread_mutex_t cond_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static int ready = 0;
static void *signaler(void *arg) {
  (void)arg;
  pthread_mutex_lock(&cond_mutex);
  ready = 1;
  pthread_cond_signal(&cond);
  pthread_mutex_unlock(&cond_mutex);
  return NULL;
}

/* once: the initializer must run exactly once across racers */
static pthread_once_t once = PTHREAD_ONCE_INIT;
static int once_count = 0;
static void init_once(void) { once_count++; }
static void *oncer(void *arg) {
  (void)arg;
  pthread_once(&once, init_once);
  return NULL;
}

/* spinlock: four workers bump a spin-guarded counter */
static pthread_spinlock_t spin;
static int spin_counter = 0;
static void *spinner(void *arg) {
  (void)arg;
  for (int i = 0; i < 100; i++) {
    pthread_spin_lock(&spin);
    spin_counter++;
    pthread_spin_unlock(&spin);
  }
  return NULL;
}

/* thread-local storage: each thread sees its own value */
static pthread_key_t tls_key;
static int tls_bad = 0;
static void *tls_worker(void *arg) {
  long want = (long)arg + 100;
  if (pthread_setspecific(tls_key, (void *)want) != 0) {
    tls_bad = 1;
    return NULL;
  }
  if (pthread_getspecific(tls_key) != (void *)want) tls_bad = 1;
  return NULL;
}

#if SYNC_PRIMS
/* semaphore: a producer-consumer pair over a one-slot
 * buffer, then a named semaphore shared by two handles */
static sem_t items, space;
static int slot, consumed;
static void *producer(void *arg) {
  (void)arg;
  for (int i = 1; i <= 20; i++) {
    sem_wait(&space);
    slot = i;
    sem_post(&items);
  }
  return NULL;
}
static void *consumer(void *arg) {
  (void)arg;
  for (int i = 0; i < 20; i++) {
    sem_wait(&items);
    consumed += slot;
    sem_post(&space);
  }
  return NULL;
}

/* rwlock: an exact counter under write holds, and four
 * readers inside at once (a barrier trips only then) */
static pthread_rwlock_t data_rw = PTHREAD_RWLOCK_INITIALIZER;
static int data = 0;
static void *rw_bump(void *arg) {
  (void)arg;
  for (int i = 0; i < 100; i++) {
    pthread_rwlock_wrlock(&data_rw);
    data++;
    pthread_rwlock_unlock(&data_rw);
  }
  return NULL;
}
static pthread_rwlock_t share_rw = PTHREAD_RWLOCK_INITIALIZER;
static pthread_barrier_t share_bar;
static pthread_mutex_t share_mutex = PTHREAD_MUTEX_INITIALIZER;
static int share_inside, share_max;
static void *share_reader(void *arg) {
  (void)arg;
  pthread_rwlock_rdlock(&share_rw);
  pthread_mutex_lock(&share_mutex);
  share_inside++;
  if (share_inside > share_max) share_max = share_inside;
  pthread_mutex_unlock(&share_mutex);
  pthread_barrier_wait(&share_bar);
  pthread_mutex_lock(&share_mutex);
  share_inside--;
  pthread_mutex_unlock(&share_mutex);
  pthread_rwlock_unlock(&share_rw);
  return NULL;
}

/* barrier: two rounds of four threads, slots checked after
 * each round, exactly one serial thread per round */
static pthread_barrier_t bar;
static int bar_slots[2][4], bar_serial, bar_early;
static pthread_mutex_t bar_mutex = PTHREAD_MUTEX_INITIALIZER;
static void *bar_worker(void *arg) {
  long tid = (long)arg;
  for (int r = 0; r < 2; r++) {
    bar_slots[r][tid] = (r + 1) * 10 + (int)tid;
    int rc = pthread_barrier_wait(&bar);
    if (rc == PTHREAD_BARRIER_SERIAL_THREAD) {
      pthread_mutex_lock(&bar_mutex);
      bar_serial++;
      pthread_mutex_unlock(&bar_mutex);
    }
    for (int i = 0; i < 4; i++) {
      if (bar_slots[r][i] != (r + 1) * 10 + i) {
        pthread_mutex_lock(&bar_mutex);
        bar_early = 1;
        pthread_mutex_unlock(&bar_mutex);
      }
    }
  }
  return NULL;
}

#endif /* SYNC_PRIMS */

static int run4(void *(*fn)(void *)) {
  pthread_t th[4];
  for (long i = 0; i < 4; i++) {
    if (pthread_create(&th[i], NULL, fn, (void *)i) != 0) return 0;
  }
  for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
  return 1;
}

int main(void) {
  report("mutex", run4(bump) && counter == 400);

  pthread_t th;
  int created = pthread_create(&th, NULL, signaler, NULL) == 0;
  if (created) {
    pthread_mutex_lock(&cond_mutex);
    while (!ready) pthread_cond_wait(&cond, &cond_mutex);
    pthread_mutex_unlock(&cond_mutex);
    pthread_join(th, NULL);
  }
  report("cond", created && ready == 1);

  report("once", run4(oncer) && once_count == 1);

  pthread_spin_init(&spin, 0);
  int spin_ok = run4(spinner) && spin_counter == 400;
  pthread_spin_destroy(&spin);
  report("spin", spin_ok);

  int tls_ok = pthread_key_create(&tls_key, NULL) == 0;
  if (tls_ok) {
    pthread_t a, b;
    tls_ok = pthread_setspecific(tls_key, (void *)7) == 0 &&
      pthread_create(&a, NULL, tls_worker, (void *)1) == 0 &&
      pthread_create(&b, NULL, tls_worker, (void *)2) == 0;
    if (tls_ok) {
      pthread_join(a, NULL);
      pthread_join(b, NULL);
      tls_ok = !tls_bad &&
        pthread_getspecific(tls_key) == (void *)7;
    }
    pthread_key_delete(tls_key);
  }
  report("tls", tls_ok);

#if SYNC_PRIMS
  sem_init(&items, 0, 0);
  sem_init(&space, 0, 1);
  pthread_t p, c;
  int sem_ok = pthread_create(&p, NULL, producer, NULL) == 0 &&
    pthread_create(&c, NULL, consumer, NULL) == 0;
  if (sem_ok) {
    pthread_join(p, NULL);
    pthread_join(c, NULL);
    sem_ok = consumed == 20 * 21 / 2;
  }
  sem_destroy(&items);
  sem_destroy(&space);
  sem_t *named = sem_open("/sync", O_CREAT, 0600, 2);
  sem_ok = sem_ok && named != SEM_FAILED;
  if (named != SEM_FAILED) {
    int v = -1;
    sem_ok = sem_ok && sem_getvalue(named, &v) == 0 && v == 2;
    sem_close(named);
    sem_unlink("/sync");
  }
  report("semaphore", sem_ok);

  int rw_ok = run4(rw_bump) && data == 400;
  pthread_barrier_init(&share_bar, NULL, 4);
  rw_ok = rw_ok && run4(share_reader) && share_max == 4;
  pthread_barrier_destroy(&share_bar);
  report("rwlock", rw_ok);

  pthread_barrier_init(&bar, NULL, 4);
  int bar_ok = run4(bar_worker) && !bar_early && bar_serial == 2;
  pthread_barrier_destroy(&bar);
  report("barrier", bar_ok);
#endif /* SYNC_PRIMS */

#if SYNC_SCHED
  {
    struct sched_param sp;
    cpu_set_t set;
    struct timespec ts;
    int ok = sched_get_priority_max(SCHED_FIFO) == 99 &&
      sched_get_priority_min(SCHED_FIFO) == 1 &&
      sched_get_priority_max(SCHED_OTHER) == 0 &&
      sched_getscheduler(0) == SCHED_OTHER;
    sp.sched_priority = 9;
    ok = ok && sched_getparam(0, &sp) == 0 && sp.sched_priority == 0;
    sp.sched_priority = 1;
    errno = 0;
    ok = ok && sched_setscheduler(0, SCHED_FIFO, &sp) == -1 &&
      errno == EPERM;
    ts.tv_sec = 9;
    ts.tv_nsec = 9;
    ok = ok && sched_rr_get_interval(0, &ts) == 0 &&
      ts.tv_sec == 0 && ts.tv_nsec == 0;
    CPU_ZERO(&set);
    ok = ok && sched_getaffinity(0, sizeof(set), &set) == 0 &&
      CPU_COUNT(&set) >= 1 && CPU_ISSET(0, &set);
    CPU_ZERO(&set);
    CPU_SET(0, &set);
    errno = 0;
    ok = ok && sched_setaffinity(0, sizeof(set), &set) == -1 &&
      errno == ENOSYS;
    ok = ok && sched_yield() == 0;
    report("sched", ok);
  }
#endif /* SYNC_SCHED */

  if (failures) return 1;
  printf("sync: all ok\n");
  return 0;
}
