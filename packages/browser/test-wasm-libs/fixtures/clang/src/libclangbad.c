/* Negative fixture: imports two symbols no host layer provides
 * (one env function, one invented wasi_snapshot_preview1 name).
 * Loading it must fail, naming both. */
__attribute__((import_module("env"), import_name("tinyc_no_such_fn")))
int tinyc_no_such_fn(void);

__attribute__((import_module("wasi_snapshot_preview1"),
             import_name("fd_not_a_function")))
int fd_not_a_function(void);

__attribute__((visibility("default")))
int bad_probe(void) { return tinyc_no_such_fn() + fd_not_a_function(); }
