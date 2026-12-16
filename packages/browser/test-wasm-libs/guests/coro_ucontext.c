/* Coroutine guest: the wasm32 run of the one coroutine
 * battery source every target runs, tests/default_libs_coro.c
 * (included whole below, so the guest and the native battery
 * program are the same program text).  The runner compiles
 * this file with -ltinycoro, this target's ordinary library
 * spelling; the native battery links the same source with no
 * library flag (see that file's header for why both are the
 * ordinary form on their target). */
#include "../../../../tests/default_libs_coro.c"
