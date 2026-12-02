/* Counting semaphores (design §6.7): the count discipline
 * (trywait EAGAIN through errno, post/getvalue/wait), a timed
 * wait that expires as ETIMEDOUT and one that succeeds once
 * posted, a producer-consumer pair driven by two semaphores,
 * a cross-thread counting run, and the named-semaphore rules
 * of the process namespace (one name one object, O_EXCL,
 * unlink removes the name while the object lives to its last
 * close). */
#include "common.h"
#include <errno.h>
#include <semaphore.h>
#include <time.h>

static struct timespec deadline_ms(long ms) {
  struct timespec ts;
  timespec_get(&ts, TIME_UTC);
  ts.tv_sec += ms / 1000;
  ts.tv_nsec += (ms % 1000) * 1000000L;
  if (ts.tv_nsec >= 1000000000L) { ts.tv_sec += 1; ts.tv_nsec -= 1000000000L; }
  return ts;
}

/* producer-consumer over a one-slot buffer */
static sem_t items, space;
static int slot, consumed_sum;
#define NITEMS 50
static void *producer(void *arg) {
  (void)arg;
  for (int i = 1; i <= NITEMS; i++) {
    sem_wait(&space);
    slot = i;
    sem_post(&items);
  }
  return 0;
}
static void *consumer(void *arg) {
  (void)arg;
  for (int i = 0; i < NITEMS; i++) {
    sem_wait(&items);
    consumed_sum += slot;
    slot = -1;
    sem_post(&space);
  }
  return 0;
}

/* counting: four threads post 25 units each */
static sem_t count_sem;
static void *poster(void *arg) {
  (void)arg;
  for (int i = 0; i < 25; i++) sem_post(&count_sem);
  return 0;
}

/* the named registry is created by whichever thread calls
 * sem_open first — here a worker, before main ever does */
static sem_t *worker_sem;
static void *named_opener(void *arg) {
  (void)arg;
  worker_sem = sem_open("/r87-worker", O_CREAT, 0600, 0);
  if (worker_sem != SEM_FAILED) sem_post(worker_sem);
  return 0;
}

int main(void) {
  int fails = 0;
  sem_t s;
  int v = -1;

  /* the count discipline on an unnamed semaphore */
  if (sem_init(&s, 0, 0) != 0) fails++;
  errno = 0;
  int tryRc = sem_trywait(&s);
  int tryErrno = errno;
  if (tryRc != -1) fails++;
  if (sem_post(&s) != 0 || sem_post(&s) != 0) fails++;
  if (sem_getvalue(&s, &v) != 0) fails++;
  int valueAfterPosts = v;
  if (sem_wait(&s) != 0 || sem_wait(&s) != 0) fails++;
  if (sem_getvalue(&s, &v) != 0 || v != 0) fails++;

  /* a timed wait on the empty semaphore expires */
  struct timespec dl = deadline_ms(150);
  errno = 0;
  int twRc = sem_timedwait(&s, &dl);
  int twErrno = errno;
  if (twRc != -1) fails++;

  /* a timed wait with a unit posted succeeds */
  if (sem_post(&s) != 0) fails++;
  dl = deadline_ms(1000);
  int twPosted = sem_timedwait(&s, &dl);
  if (twPosted != 0) fails++;
  if (sem_destroy(&s) != 0) fails++;
  report("sem_count", tryErrno, valueAfterPosts, twPosted, twErrno);

  /* producer-consumer: every item consumed exactly once */
  sem_init(&items, 0, 0);
  sem_init(&space, 0, 1);
  pthread_t p, c;
  pthread_create(&p, 0, producer, 0);
  pthread_create(&c, 0, consumer, 0);
  pthread_join(p, 0);
  pthread_join(c, 0);
  if (consumed_sum != NITEMS * (NITEMS + 1) / 2) fails++;
  sem_destroy(&items);
  sem_destroy(&space);

  /* counting across threads: 100 posts, 100 waits */
  sem_init(&count_sem, 0, 0);
  pthread_t th[4];
  for (long i = 0; i < 4; i++) pthread_create(&th[i], 0, poster, (void *)i);
  int got = 0;
  for (int i = 0; i < 100; i++) got += sem_wait(&count_sem) == 0;
  for (int i = 0; i < 4; i++) pthread_join(th[i], 0);
  if (got != 100) fails++;
  sem_destroy(&count_sem);

  /* a worker thread creates the named registry first */
  pthread_t nt;
  pthread_create(&nt, 0, named_opener, 0);
  pthread_join(nt, 0);
  int worker_named = worker_sem != SEM_FAILED;
  if (worker_named) {
    /* the post landed before the join returned */
    worker_named = sem_wait(worker_sem) == 0;
    sem_close(worker_sem);
    sem_unlink("/r87-worker");
  }
  if (!worker_named) fails++;
  report("sem_prodcons", consumed_sum, got, worker_named, 0);

  /* named semaphores: one name, one object, for the process */
  sem_t *a = sem_open("/r87", O_CREAT, 0600, 3);
  if (a == SEM_FAILED) fails++;
  if (sem_getvalue(a, &v) != 0 || v != 3) fails++;
  sem_t *b = sem_open("/r87", 0);
  if (b == SEM_FAILED) fails++;
  /* the second handle names the same semaphore */
  if (sem_post(b) != 0) fails++;
  if (sem_getvalue(a, &v) != 0 || v != 4) fails++;
  if (sem_wait(a) != 0) fails++;
  if (sem_getvalue(b, &v) != 0 || v != 3) fails++;
  int sharedValue = v;

  errno = 0;
  sem_t *dupe = sem_open("/r87", O_CREAT | O_EXCL, 0600, 0);
  int dupeErrno = errno;
  if (dupe != SEM_FAILED) fails++;

  errno = 0;
  sem_t *missing = sem_open("/r87-missing", 0);
  int missingErrno = errno;
  if (missing != SEM_FAILED) fails++;

  /* unlink removes the name at once; the object lives until
   * its last close, and the name can be created afresh */
  if (sem_unlink("/r87") != 0) fails++;
  errno = 0;
  if (sem_open("/r87", 0) != SEM_FAILED || errno != ENOENT) fails++;
  if (sem_getvalue(a, &v) != 0 || v != 3) fails++;
  sem_t *fresh = sem_open("/r87", O_CREAT, 0600, 7);
  if (fresh == SEM_FAILED) fails++;
  if (sem_getvalue(fresh, &v) != 0) fails++;
  int freshValue = v;
  if (fresh != SEM_FAILED) { sem_close(fresh); sem_unlink("/r87"); }
  if (a != SEM_FAILED) sem_close(a);
  if (b != SEM_FAILED) sem_close(b);
  report("sem_named", dupeErrno, missingErrno, sharedValue, freshValue);

  return fails ? 2 : 0;
}
