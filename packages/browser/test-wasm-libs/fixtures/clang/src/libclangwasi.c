/* WASI-using clang side module. wasi-libc is statically linked
 * into the module: the printf and clock calls below leave it
 * only as wasi_snapshot_preview1 imports (fd_write,
 * clock_time_get). The args/environ/file exercises call
 * preview1 directly: routing them through wasi-libc would pull
 * in its preopen/environ bookkeeping, which allocates — and a
 * statically linked dlmalloc claims the whole linear memory
 * through sbrk, a heap model with no per-module form on a
 * shared process memory (wasi-sdk itself refuses that link
 * for a shared module: undefined __heap_base/__heap_end). */
#include <stdio.h>
#include <time.h>
#include <stdint.h>
#include <string.h>

typedef int32_t errno_t;
typedef struct { uint32_t buf; uint32_t len; } iovec_t;

__attribute__((import_module("wasi_snapshot_preview1"),
               import_name("args_sizes_get")))
errno_t wasi_args_sizes_get(uint32_t *argc, uint32_t *argv_buf_size);
__attribute__((import_module("wasi_snapshot_preview1"),
               import_name("args_get")))
errno_t wasi_args_get(char **argv, char *buf);
__attribute__((import_module("wasi_snapshot_preview1"),
               import_name("environ_sizes_get")))
errno_t wasi_environ_sizes_get(uint32_t *count, uint32_t *size);
__attribute__((import_module("wasi_snapshot_preview1"),
               import_name("environ_get")))
errno_t wasi_environ_get(char **env, char *buf);
__attribute__((import_module("wasi_snapshot_preview1"),
               import_name("path_open")))
errno_t wasi_path_open(uint32_t dirfd, uint32_t dirflags,
                       const char *path, uint32_t path_len,
                       uint16_t oflags, uint64_t rights_base,
                       uint64_t rights_inheriting, uint16_t fdflags,
                       uint32_t *result_fd);
__attribute__((import_module("wasi_snapshot_preview1"),
               import_name("fd_write")))
errno_t wasi_fd_write(uint32_t fd, const iovec_t *iovs, uint32_t iovs_len,
                      uint32_t *nwritten);
__attribute__((import_module("wasi_snapshot_preview1"),
               import_name("fd_read")))
errno_t wasi_fd_read(uint32_t fd, const iovec_t *iovs, uint32_t iovs_len,
                     uint32_t *nread);
__attribute__((import_module("wasi_snapshot_preview1"),
               import_name("fd_seek")))
errno_t wasi_fd_seek(uint32_t fd, int64_t offset, uint32_t whence,
                     uint64_t *newoffset);
__attribute__((import_module("wasi_snapshot_preview1"),
               import_name("fd_close")))
errno_t wasi_fd_close(uint32_t fd);

__attribute__((visibility("default")))
int wasi_hello(void) {
  printf("hello from clang wasi module\n");
  fflush(stdout);
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
  return ts.tv_sec >= 0 ? 42 : -2;
}

static char *arg_ptrs[8];
static char arg_buf[256];

__attribute__((visibility("default")))
int wasi_argc(void) {
  uint32_t argc = 0, size = 0;
  if (wasi_args_sizes_get(&argc, &size) != 0) return -1;
  if (argc > 8 || size > sizeof(arg_buf)) return -2;
  if (wasi_args_get(arg_ptrs, arg_buf) != 0) return -3;
  return (int)argc;
}

static char *env_ptrs[16];
static char env_buf[1024];

__attribute__((visibility("default")))
int wasi_env_len(void) {
  uint32_t count = 0, size = 0;
  if (wasi_environ_sizes_get(&count, &size) != 0) return -1;
  if (count > 16 || size > sizeof(env_buf)) return -2;
  if (wasi_environ_get(env_ptrs, env_buf) != 0) return -3;
  const char *prefix = "CLANG_WASI_ENV=";
  size_t plen = strlen(prefix);
  for (uint32_t i = 0; i < count; i++) {
    if (strncmp(env_ptrs[i], prefix, plen) == 0) {
      return (int)strlen(env_ptrs[i] + plen);
    }
  }
  return -4;
}

/* Create a file under the preopen (fd 3), write to it, reopen
 * it and read back from a seek offset: '1' + '2' + '3' = 150. */
__attribute__((visibility("default")))
int wasi_file_roundtrip(void) {
  const char *path = "clang-roundtrip.txt";
  const uint64_t rights_rw = (1ull << 1) | (1ull << 6);  /* FD_READ|FD_WRITE */
  uint32_t fd = 0;
  errno_t e = wasi_path_open(3, 0, path, (uint32_t)strlen(path),
                             1 /* OFLAGS_CREAT */ | 8 /* OFLAGS_TRUNC */,
                             rights_rw, rights_rw, 0, &fd);
  if (e) return -10;
  static const char data[6] = { 'a', 'b', 'c', '1', '2', '3' };
  iovec_t iov = { (uint32_t)(uintptr_t)data, 6 };
  uint32_t nwritten = 0;
  e = wasi_fd_write(fd, &iov, 1, &nwritten);
  if (e || nwritten != 6) { wasi_fd_close(fd); return -11; }
  if (wasi_fd_close(fd)) return -12;
  e = wasi_path_open(3, 0, path, (uint32_t)strlen(path), 0,
                     rights_rw, rights_rw, 0, &fd);
  if (e) return -13;
  uint64_t newoffset = 0;
  e = wasi_fd_seek(fd, 3, 0 /* WHENCE_SET */, &newoffset);
  if (e || newoffset != 3) { wasi_fd_close(fd); return -14; }
  char buf[4] = { 0, 0, 0, 0 };
  iovec_t riov = { (uint32_t)(uintptr_t)buf, 3 };
  uint32_t nread = 0;
  e = wasi_fd_read(fd, &riov, 1, &nread);
  wasi_fd_close(fd);
  if (e || nread != 3) return -15;
  return buf[0] + buf[1] + buf[2];
}
