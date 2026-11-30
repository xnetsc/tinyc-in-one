// OPFS mount for the browser package's OPFS flavor build
// (build.sh with OPFS_FLAVOR=1; see the WasmFS OPFS section in
// index.mjs). This file is compiled only into that flavor.
//
// The WasmFS OPFS backend serves its file operations from a
// dedicated proxy worker thread: creating the backend spawns that
// thread and blocks until it has started. The spawn handshake is
// relayed through the module host thread's JS event loop, so
// creating the backend from the host thread — which is where the
// glue layer's synchronous export calls run — deadlocks: the host
// thread waits in the spawn while the relay that would complete
// the spawn waits for the host thread. Creating it on a real
// pthread of the module works, because the host thread stays free
// to relay. The three exports below are the glue layer's handle
// on that arrangement:
//
//   tinyc_opfs_mount()   starts the mount on a detached pthread
//                        (idempotent; 0 once started or already
//                        under way, nonzero if the thread could
//                        not be created)
//   tinyc_opfs_mount_status()
//                        0 = not started, 1 = mount running,
//                        2 = mount finished
//   tinyc_opfs_mount_result()
//                        valid once the status is 2: the
//                        wasmfs_create_directory return value —
//                        0 when /opfs is mounted on the OPFS
//                        backend, a negative errno otherwise
//                        (-1 when the backend itself came back
//                        null)

#include <emscripten/wasmfs.h>

#include <pthread.h>
#include <stdatomic.h>

static atomic_int tinyc_opfs_state; /* 0 idle, 1 running, 2 done */
static int tinyc_opfs_result;

static void* tinyc_opfs_mount_thread(void* unused) {
  (void)unused;
  backend_t backend = wasmfs_create_opfs_backend();
  int rc = backend ? wasmfs_create_directory("/opfs", 0777, backend) : -1;
  tinyc_opfs_result = rc;
  atomic_store_explicit(&tinyc_opfs_state, 2, memory_order_release);
  return NULL;
}

int tinyc_opfs_mount(void) {
  int expected = 0;
  if (!atomic_compare_exchange_strong(&tinyc_opfs_state, &expected, 1)) {
    return 0; /* already started or finished */
  }
  pthread_t thread;
  int rc = pthread_create(&thread, NULL, tinyc_opfs_mount_thread, NULL);
  if (rc != 0) {
    tinyc_opfs_result = -1;
    atomic_store_explicit(&tinyc_opfs_state, 2, memory_order_release);
    return rc;
  }
  pthread_detach(thread);
  return 0;
}

int tinyc_opfs_mount_status(void) {
  return atomic_load_explicit(&tinyc_opfs_state, memory_order_acquire);
}

int tinyc_opfs_mount_result(void) {
  return tinyc_opfs_result;
}
