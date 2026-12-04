/* Pure-computation clang side module: no WASI use. Its data
 * export (clang_counter) is read and written from the host to
 * prove data exports land at the loader-assigned address. */
static int seed = 20;

__attribute__((visibility("default"))) int clang_counter = 7;

__attribute__((visibility("default")))
int calc_add(int a, int b) { return a + b + seed; }

__attribute__((visibility("default")))
int calc_counter(void) { return clang_counter; }

__attribute__((visibility("default")))
int calc_bump(void) { return ++clang_counter; }
