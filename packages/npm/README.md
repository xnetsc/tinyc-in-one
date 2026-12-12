# tinyc for Node.js

**English** | [简体中文](README.zh-CN.md)

TinyC (TCC) as an embedded compiler in Node.js. The package bundles
one dual-form native file per target — the same file is the `tcc`
command and the libtcc library — together with the headers and
libraries it needs, and drives it with koffi.

## Install

```
npm install @xnetx/tinyc
```

The native files for your host ship in a per-host subpackage,
`@xnetx/tinyc-native-<host-triple>`, which npm installs
automatically as an optional dependency. The main package also
works standalone when it carries its own staged files. Either way
the layout under the package root is the unified one shared by all
the native packages:

```
<package root>/
├─ packaging-manifest.json     the (host, target) combinations, and the component index
├─ natives/<host-triple>/toolchain/<target-triple>/tinyc[.exe]
└─ sysroot/<target-triple>/    the host's own target sysroot
```

A package carries only its own host-and-target combination: the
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

Roots are searched in order: `$TINYC_DIST`, the installed
subpackage, then this package itself. The host triple is detected
from the platform (`$TINYC_HOST_TRIPLE` overrides detection,
`$TINYC_TRIPLE` is an alias); the target defaults to the host
(`$TINYC_TARGET_TRIPLE` selects a cross target). `$TINYC_NATIVE`
points at the dual-form file itself, bypassing the manifest
lookup. A combination the package does not contain fails with an
error naming the host, the target, and the combinations available.
Hosts and targets are 64-bit only.

The host/target matrix and the run rule (a compiled program runs
in-process only when the target is the host's own platform; cross
combinations compile to files) are in the
[repository README](../../README.md).

## Command-line style

```js
const tcc = require('@xnetx/tinyc');

const code = tcc.runCli(['hello.c', '-o', 'hello']);  // exit code
const [code2, output] = tcc.runCliCapture(['--version']);
```

`runCli` fills in argv[0] with the native file's own path, so the
compiler finds its bundled headers and libraries. The host process is
never exited; the return value is the compiler's exit code.

## API style

```js
const s = new tcc.State();
s.addIncludePath('/path/to/headers');     // local paths, used as-is
s.addFile('/path/to/libfoo.a');
s.compileString('int add(int a, int b){ return a + b; }');
const add = s.function('add', 'int', ['int', 'int']);
console.log(add(19, 23)); // 42
s.close();
```

Compile errors throw `tcc.TinyCError` and are also collected in
`s.errors`; they are not printed.

## Examples

The `examples/` directory of this package carries five small,
runnable programs, one per typical way of using the compiler.
Each example is self-contained (source plus a `run.sh`), and
`examples/build-all.sh` compiles all five against the installed
package in one go:

```
cd node_modules/@xnetx/tinyc/examples   # or this package's root
./build-all.sh                          # compile all five
./01-node-embedded/run.sh               # run one
```

Examples 01–03 share one C program (`digest.c`) unchanged: it
finds an e-mail address in a sentence with a PCRE2 named-group
match and prints the address's SHA-256 digest from mbedTLS —
two of the bundled default libraries doing real work, with
deterministic output.

### 01 — Compile and run C inside Node.js

The API style end to end: a `State` compiles `digest.c` in
this process, links PCRE2 and mbedTLS crypto, and runs the
program's `main` in-process. (Static archives are added after
the source is compiled: an archive's members are selected by
the undefined symbols the compile produced, the same order
rule as source files before `-l` on the command line.)

Source: `examples/01-node-embedded/run.js` (+ `digest.c`) ·
Run: `./01-node-embedded/run.sh`

![Example 01: compiling and running C in-process from Node.js](examples/images/example-01-node-embedded.png)

### 02 — The command line: build a native executable

The same `digest.c`, built by the dual-form file acting as
the `tcc` command, into a native executable that then runs
on its own:

```
tinyc digest.c -lpcre2 -lmbedcrypto -o digest
./digest
```

Source: `examples/02-cli-native/digest.c` ·
Run: `./02-cli-native/run.sh`

![Example 02: building and running a native executable](examples/images/example-02-cli-native.png)

### 03 — Cross-compile for aarch64

The same package also carries the aarch64 compiler: the same
source builds for `aarch64-linux-gnu` without leaving the
host, and runs under `qemu-aarch64`. The output is identical
to the native run — same source, same libraries, another
target.

Source: `examples/03-cross-aarch64/digest.c` ·
Run: `./03-cross-aarch64/run.sh`

![Example 03: cross-compiling for aarch64 and running it under qemu](examples/images/example-03-cross-aarch64.png)

### 04 — A C program as a single JavaScript file (browser)

With the sibling `tinyc-web` package, the compiler itself —
built to WebAssembly — compiles `guest.c` into one
self-contained JavaScript product. A page that includes the
product file and calls `TinycProduct.run()` runs the
program; nothing else is needed. `build-product.mjs` drives
a headless Chromium to build the product and run the page.

Source: `examples/04-browser-product/guest.c` ·
Run: `./04-browser-product/run.sh`

![Example 04: a single-file JavaScript product running in a page](examples/images/example-04-browser-product.png)

### 05 — Bare metal: a cpu-only (flat) program

The `x86_64-none` compiler builds `payload.c` — no operating
system underneath — against the bundled platform library.
The payload prints over the serial console and probes the
CPU's virtualization facility through the platform library's
data-level API. Because the payload references the
virtualization surface, the link forms a *deployment unit*:
the compiler places the target's peer service image,
`service-x86_64-peer-none.img`, and its partition plan,
`peerplan-x86_64.bin`, next to the output binary — the pair
is a separate component, fetched at exactly that moment
(through the package API, which this example's compile uses)
and never for a program that does not reference the surface.
The
example then packs the flat binary into a BIOS disk image
(the boot stubs are the repository's, under
`tests/tinycplat/stubs/`) and boots it under
`qemu-system-x86_64`.

Source: `examples/05-flat-virt/payload.c` ·
Run: `./05-flat-virt/run.sh`

![Example 05: a bare-metal payload, its deployment unit, and its serial output under qemu-system](examples/images/example-05-flat-virt.png)

## Running programs and loading images

`State#run(args, mode)` runs the compiled program's `main` with
an execution mode and returns how it terminated:

```js
const status = s.run([], 'subprocess');
// { kind: 'exited', exitCode: 42 } or { kind: 'signaled', signal: 11 }
```

Mode `'in-process'` (the default) runs the program in this
process: it shares the process, and a crash takes the host down
with it. Mode `'subprocess'` runs it in a child process and
reports its real termination status — exit code, or the signal
that killed it — while this process stays alive. Neither mode
is a security sandbox: the child runs with this process's
credentials.

`tcc.loadImage(path)` and `tcc.loadImageMemory(buffer)` load an
executable image (ELF on ELF hosts, PE on Windows) with the
user-mode loader: the image is mapped, relocated and bound by
the loader itself and runs without the system loader and
without being executed from disk. Only position-independent
images are supported; dependencies found next to the image are
loaded recursively, other dependencies come from the host
process. `image.run(args, mode)` runs an image with the same
two modes; `image.symbol(name)` returns an exported symbol's
address.

## Host functions

`addSymbol` registers a JS function the compiled code can call
by name (`tcc_add_symbol`); the signature mirrors
`State#function`:

```js
s.addSymbol('host_mul', (a, b) => a * b, 'int', ['int', 'int']);
s.compileString('extern int host_mul(int, int);\n' +
  'int use_host(void){ return host_mul(6, 7); }');
```

Scope: the registered pointer is a callback into this process,
so the symbol resolves only for in-process execution — MEMORY
output after `relocate()`, reached via `function()`. File output
is not supported: once a host symbol is registered,
`outputFile()` throws instead of writing a file with this
process's addresses baked in. A subprocess `run()` on Windows
likewise throws: mirror transfer cannot carry a JS callback
into a child process, which has no registration for it. On
POSIX the subprocess is a fork of this process, inherits the
registration, and the run reports the child's real termination.
Registrations are held until `close()`.

## Output (IO)

Compiler output goes through the TCCIO interface. Default is the
process's real stdout/stderr. Alternatives:

```js
tcc.runCli(args, { io: 'capture' });                    // via runCliCapture
tcc.runCli(args, { io: tcc.IO.file('build.log') });     // to a file
tcc.runCli(args, { io: tcc.IO.callback({ out: fn }) }); // fn(Buffer)
tcc.runCli(args, { io: process.stdout });               // any Writable
```

IO callbacks run synchronously on the calling thread, matching the
compiler's synchronous IO calls.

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
node bundle_native.js   # after ../../build.sh
npm test
```
