# tinyc for Python

**English** | [简体中文](README.zh-CN.md)

TinyC (TCC) as an embedded compiler in Python. The package bundles one
dual-form native file per target — the same file is the `tcc` command
and the libtcc library — together with the headers and libraries it
needs. The binding is `ctypes` only, with no extra native components.

## Install

```
pip install tinyc
```

Wheels are published per host platform tag (`manylinux` x86_64 /
aarch64, `win_amd64`, `macosx` arm64 / x86_64). Inside the wheel,
the `tinyc` package uses the unified layout shared by all the
native packages:

```
tinyc/
├─ packaging-manifest.json     the (host, target) combinations, and the component index
├─ natives/<host-triple>/toolchain/<target-triple>/tinyc[.exe]
└─ sysroot/<target-triple>/    the host's own target sysroot
```

A wheel carries only its own host-and-target combination: the
compiler for the host's own target and that target's sysroot.
Every other target is a pair of downloadable components — a
compiler component and a sysroot component — listed in the
manifest's `components` section with their sha256 hashes. The
first time a cross target is used, the package downloads the two
components automatically, verifies them against the manifest,
and unpacks them into a per-user component cache; later uses
resolve from the cache. A flat target's service image is a
separate component of its own, not part of the sysroot
component: it is downloaded only when a compiled program
actually references the service surface, at the moment the link
places it next to the output to form the deployment unit.
Compiling for the host's own target never
downloads anything. The canonical source of the components is
the matching GitHub Release's assets; a deployment can point the
package at a mirror with the `TINYC_COMPONENT_BASE_URL` setting
and relocate the cache with `TINYC_COMPONENT_CACHE`.

The host triple is detected from the platform (`$TINYC_HOST_TRIPLE`
overrides detection, `$TINYC_TRIPLE` is an alias); the target
defaults to the host (`$TINYC_TARGET_TRIPLE` selects a cross
target). `$TINYC_DIST` overrides the package root used for the
lookup, and `$TINYC_NATIVE` points at the dual-form file itself,
bypassing the manifest lookup. A combination the wheel does not
contain fails with an error naming the host, the target, and the
combinations available. Hosts and targets are 64-bit only.

The host/target matrix and the run rule (a compiled program runs
in-process only when the target is the host's own platform; cross
combinations compile to files) are in the
[repository README](../../README.md).

## Command-line style

```python
import tinyc

code = tinyc.run_cli(["hello.c", "-o", "hello"])   # returns exit code
code, output = tinyc.run_cli_capture(["--version"])  # captured output
```

`run_cli` fills in argv[0] with the native file's own path, so the
compiler finds its bundled headers and libraries. The host process is
never exited; the return value is the compiler's exit code.

## API style

```python
import ctypes, tinyc

with tinyc.State() as s:
    s.add_include_path("/path/to/headers")     # local paths, used as-is
    s.add_file("/path/to/libfoo.a")
    s.compile_string("int add(int a, int b){ return a + b; }")
    add = s.function("add", ctypes.c_int, ctypes.c_int, ctypes.c_int)
    assert add(19, 23) == 42
```

Compile errors raise `tinyc.TinyCError` and are also collected in
`s.errors`; they are not printed.

## Running programs and loading images

`State.run_mode(args, mode)` runs the compiled program's `main`
with an execution mode and returns a `RunStatus`:

```python
status = s.run_mode(["a", "b"], mode="subprocess")
status.kind       # "exited" or "signaled"
status.exit_code  # when kind == "exited"
status.signal     # when kind == "signaled"
```

Mode `"in-process"` (the default) is `run()`: the program shares
this process, and a crash takes the host down with it. Mode
`"subprocess"` runs the program in a child process and reports
how it terminated — exit code, or the signal that killed it —
while this process stays alive. Neither mode is a security
sandbox: the child runs with this process's credentials.

`tinyc.load_image(path)` and `tinyc.load_image_memory(data)`
load an executable image (ELF on ELF hosts, PE on Windows) with
the user-mode loader: the image is mapped, relocated and bound
by the loader itself and runs without the system loader and
without being executed from disk. Only position-independent
images are supported; dependencies found next to the image are
loaded recursively, other dependencies come from the host
process. `Image.run(args, mode)` runs an image with the same
two modes; `Image.symbol(name)` returns an exported symbol's
address.

## Host functions

`add_symbol` registers a Python callable the compiled code can
call by name (`tcc_add_symbol`); the signature mirrors
`State.function`:

```python
s.add_symbol("host_mul", lambda a, b: a * b,
             ctypes.c_int, ctypes.c_int, ctypes.c_int)
s.compile_string("extern int host_mul(int, int);\n"
                 "int use_host(void){ return host_mul(6, 7); }")
```

Scope: the registered address lives in this process, so the
symbol resolves only for in-process execution — MEMORY output,
reached via `run()` or `function()`. File output is not
supported: once a host symbol is registered, `output_file()`
raises instead of writing a file with this process's addresses
baked in.

## Output (IO)

Compiler output goes through the TCCIO interface. Default is the
process's real stdout/stderr. Alternatives:

```python
tinyc.run_cli(args, io="capture")                      # via run_cli_capture
tinyc.run_cli(args, io=tinyc.IO.file("build.log"))     # to a file
tinyc.run_cli(args, io=tinyc.IO.callback(out=my_fn))   # my_fn(bytes)
tinyc.run_cli(args, io=open("log", "wb"))              # any binary file object
```

## SIMD intrinsics

The bundled headers include SIMD intrinsic headers for every
target, in the sysroot's `lib/tcc/include/` — the compiler's
default include path, so there is nothing extra to install and
no `-I` to add:

- AArch64 targets: `#include <arm_neon.h>` — the ACLE NEON
  surface; the dot-product family needs `-march=armv8.2-a+dotprod`
  or a later baseline.
- x86-64 targets: `#include <immintrin.h>` — SSE, SSE2, SSSE3,
  SSE4, AVX, AVX2, FMA, F16C and the AVX-512 subsets, gated by
  `-march` (`x86-64-v3` for AVX2 level, `x86-64-v4` for AVX-512).
- riscv64 target: `#include <riscv_vector.h>` — the RVV 1.0 API
  in fixed-length form; requires `-march` with the V extension,
  e.g. `rv64gcv_zvl256b`.

The root README's "SIMD intrinsics" section lists, per header,
which instructions are covered and which extensions are not
provided.

## Tests

```
python3 bundle_native.py   # after ../../build.sh
python3 -m unittest discover -s tests
```
