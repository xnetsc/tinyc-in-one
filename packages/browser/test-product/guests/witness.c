/* The thread-tier witness: main spins on a flag that only the
 * worker thread can set. The spin makes no shim call, so a
 * cooperative scheduler never regains control — the worker is
 * never scheduled and the program cannot finish. On the real
 * tier the worker runs on its own thread and releases main.
 * A product that can only run the cooperative tier therefore
 * cannot run this program; a product that reaches the real
 * tier where the environment provides it completes it. */
#include <stdio.h>
#include <pthread.h>

static volatile int released = 0;

static void *releaser(void *arg) {
  (void)arg;
  released = 1;
  return NULL;
}

int main(void) {
  pthread_t th;
  if (pthread_create(&th, NULL, releaser, NULL) != 0) {
    printf("pthread_create failed\n");
    return 1;
  }
  while (!released) { }
  pthread_join(th, NULL);
  printf("witness: released\n");
  return 0;
}
