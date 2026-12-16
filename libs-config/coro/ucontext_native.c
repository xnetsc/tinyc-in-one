/* ucontext_native.c - the libtinycoro unit for the targets
 * whose system C library provides the ucontext functions
 * itself (the linux-gnu targets' glibc and the darwin
 * targets' libSystem both export getcontext, setcontext,
 * makecontext and swapcontext, and the shipped headers
 * declare them).
 *
 * The archive is part of the bundled set on every target so
 * the set's shape is the same everywhere; on these targets
 * it deliberately defines no part of the surface, so the
 * system's own implementation is the one a program gets,
 * with or without -ltinycoro on its link line.  The
 * implementations for the targets whose C library lacks the
 * surface are ucontext_android.c, ucontext_windows.c and
 * ucontext_wasm.c in this directory.
 *
 * The one symbol below exists because the toolchain's
 * archiver drops a member that defines no symbol at all
 * (measured: the archive came back empty); it is never
 * referenced and is pulled into no program. */
int tinyc_coro_native_unit;
