/* Threaded product: four pthread workers bump a mutex-guarded
 * counter; main joins them and prints the total. The pthread
 * surface is part of the product runtime's shims — the product
 * declares no side modules, so its directory holds the product
 * file alone. Integer arithmetic only. */
#include <stdio.h>
#include <pthread.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int counter = 0;

static void *worker(void *arg) {
  int id = *(int *)arg;
  for (int i = 0; i < 100; i++) {
    pthread_mutex_lock(&lock);
    counter++;
    pthread_mutex_unlock(&lock);
  }
  printf("thread %d done\n", id);
  return NULL;
}

int main(void) {
  pthread_t th[4];
  int ids[4] = {0, 1, 2, 3};
  for (int i = 0; i < 4; i++) {
    if (pthread_create(&th[i], NULL, worker, &ids[i]) != 0) {
      printf("pthread_create failed\n");
      return 1;
    }
  }
  for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
  printf("counter: %d\n", counter);
  return 0;
}
