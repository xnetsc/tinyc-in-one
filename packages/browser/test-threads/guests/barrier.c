/* Barriers (design §6.9): three rounds of four threads; in
 * each round every thread fills its slot before the barrier
 * and reads all slots back after it, so a thread that passed
 * early would see an unfilled slot. Exactly one thread per
 * round must see PTHREAD_BARRIER_SERIAL_THREAD, and the
 * barrier is reused across all rounds. */
#include "common.h"

#define NTHREADS 4
#define NROUNDS 3
static pthread_barrier_t bar;
static int slots[NROUNDS][NTHREADS];
static int serial_count, early;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

static void *worker(void *arg) {
  long tid = (long)arg;
  for (int r = 0; r < NROUNDS; r++) {
    slots[r][tid] = (r + 1) * 10 + (int)tid;
    int rc = pthread_barrier_wait(&bar);
    if (rc == PTHREAD_BARRIER_SERIAL_THREAD) {
      pthread_mutex_lock(&mutex);
      serial_count++;
      pthread_mutex_unlock(&mutex);
    } else if (rc != 0) {
      pthread_mutex_lock(&mutex);
      early = 1;
      pthread_mutex_unlock(&mutex);
    }
    for (int i = 0; i < NTHREADS; i++) {
      if (slots[r][i] != (r + 1) * 10 + i) {
        pthread_mutex_lock(&mutex);
        early = 1;
        pthread_mutex_unlock(&mutex);
      }
    }
  }
  return 0;
}

int main(void) {
  int fails = 0;
  pthread_t th[NTHREADS];

  int initZero = pthread_barrier_init(&bar, 0, 0);
  if (initZero != EINVAL) fails++;

  if (pthread_barrier_init(&bar, 0, NTHREADS) != 0) fails++;
  for (long i = 0; i < NTHREADS; i++)
    pthread_create(&th[i], 0, worker, (void *)i);
  for (int i = 0; i < NTHREADS; i++) pthread_join(th[i], 0);
  if (early) fails++;
  if (serial_count != NROUNDS) fails++;

  if (pthread_barrier_destroy(&bar) != 0) fails++;
  int waitDestroyed = pthread_barrier_wait(&bar);
  if (waitDestroyed != EINVAL) fails++;

  report("barrier", serial_count, early, initZero, waitDestroyed);
  return fails ? 2 : 0;
}
