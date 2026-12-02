/* The synchronization family the wasm32 pthread surface
 * declares, one measured line each: mutex, condition
 * variable, once, spinlock and thread-local storage. Every
 * check prints its own line; any failure makes the program
 * exit nonzero, so the final line is printed only when the
 * whole family held. */
#include <stdio.h>
#include <pthread.h>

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

  if (failures) return 1;
  printf("sync: all ok\n");
  return 0;
}
