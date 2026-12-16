# tinyc-embedded

**English** | [简体中文](README.zh-CN.md)

TinyC (TCC 0.9.28rc) packaged as an embedded compiler: the compiler
itself plus its headers and libraries, distributed as one dual-form
native file per target and as per-ecosystem packages for Node.js,
Python, Java, Android, and the browser.

## The dual-form file

`build/dist/x86_64-linux-gnu/bin/tinyc` is a single file that is both:

- an executable — run it and it behaves as the `tcc` command;
- a library — `dlopen` it and call the libtcc `tcc_*` API, or call
  the exported `tinyc_main(argc, argv)` / `tinyc_main_io(argc, argv,
  io)` for command-line semantics inside a host process. Calling
  `tinyc_main` returns the exit code; it does not exit the host.

How it is built (see `build.sh`, `patches/apply_patches.py`):

- `tcc.c` (a unity build including `libtcc.c`) is compiled `-fPIC`
  and linked `-pie -Wl,--export-dynamic`, with its `main` renamed to
  the exported `tinyc_main` and a thin real `main` forwarding to it.
- glibc refuses to dlopen executables carrying the `DF_1_PIE` flag,
  so `tools/clear_pie_flag.py` clears that bit after linking;
  execution is unaffected and the same file then dlopens.
- `-dumpmachine` / `-dumpversion` set a flag on the state instead of
  calling `exit(0)`; `tinyc_main` checks the flag and returns 0.

Per platform, the same idea takes the form the platform allows:

- **Linux** — the PIE file above: executable and `dlopen`-able as-is.
- **Windows** — an EXE with an export table. `LoadLibrary` can load
  it; the host glue then calls the exported `tinyc_init()` once
  before using `tinyc_main` / `tcc_*`.
- **macOS** — a PIE executable cannot be `dlopen`ed (Mach-O `MH_PIE`
  and `MH_DYLIB` are mutually exclusive), so the file carries a
  prebuilt dylib segment that the package glue extracts to a cache
  directory and `dlopen`s. To the user it is still one file.

## Two entry styles

Every package exposes the same two entry styles over the one file:

- **Command-line style** — pass an argument array, get an exit code.
  The glue fills `argv[0]` with the native file's own path so the
  compiler finds its bundled headers and libraries. `tinyc_main`
  keeps process-global state: calls are serialized by the glue and
  must not run concurrently or reentrantly.
- **Session style** — hold a state object (wrapping `tcc_new` /
  `TCCState`) and drive the `tcc_*` API step by step: add paths,
  compile strings or files, produce an output file, or relocate into
  memory and call compiled functions directly.

## IO

Compiler-owned output goes through the `TCCIO` interface
(`core/tinyc_io.h`): `write_out` / `write_err` / `read_in` / `flush`
plus a context pointer. Each TCCState carries its own IO, installed
with `tcc_set_io`; there is no process-wide current IO, and a state
with none installed uses the default implementation, which writes
directly to the process's real stdio. Ready-made implementations:
`tcc_io_stdio`, `tcc_io_buffer` (separate or merged channels),
`tcc_io_file`, `tcc_io_fd`, `tcc_io_FILE`, `tcc_io_callback`,
`tcc_io_null`, `tcc_io_tee`. The compiler's error path, help,
version, search-path output and `-E` preprocessor output are routed
through the owning state's IO; the host process's fd 0/1/2 are never
replaced. While a compiled program runs in-process (see the run
rule below), its stdin/stdout/stderr are connected to the running
state's IO for the duration of that run. Each package lets you pass
your own callbacks, streams, or file objects instead — see the
package sections.

## Hosts and targets

A **host** is where TCC itself runs; a **target** is what it
compiles for. One binary serves one target. A package carries
only its own host-and-target combination — that target's binary
next to its sysroot; every other target is a pair of downloadable
components (a compiler component and a sysroot component) that
the package fetches automatically, verifies against the sha256
hashes in its bundled packaging manifest, and caches per user
the first time the target is used. A flat target's service image
is a separate component of its own — not part of its sysroot
component — and is fetched only when a compiled program actually
references the service surface, at the moment the link places
the image next to the output to form the deployment unit; a
program that never references the surface never downloads it.
Hosts and targets
are 64-bit only — on a 32-bit host the loaders report the host as
unsupported instead of falling back to another platform's files.

Hosts:

| Host triple | Form |
|---|---|
| `x86_64-linux-gnu` | native packages (glibc) |
| `aarch64-linux-gnu` | native packages (glibc) |
| `x86_64-w64-mingw32` | native packages (Windows x86-64) |
| `arm64-apple-darwin` | native packages (macOS) |
| `x86_64-apple-darwin` | native packages (macOS) |
| `aarch64-linux-android`, `x86_64-linux-android` | Android AAR; host and target are the device |

Targets (12): `x86_64-linux-gnu`, `aarch64-linux-gnu`,
`riscv64-linux-gnu`, `x86_64-w64-mingw32`, `aarch64-linux-android`,
`x86_64-linux-android`, `arm64-apple-darwin`, `x86_64-apple-darwin`,
`wasm32-wasi`, `x86_64-none`, `aarch64-none`, `riscv64-none`. The
output formats each target can produce (ELF / PE / Mach-O /
WebAssembly / flat binary image, with file extensions) are
recorded in that target's `manifest.json` `outputs` field and are
the same in every package.

The three `-none` targets are cpu-only: no operating system, no
libc, no crt. Output is a flat binary image whose first byte is
the entry point, linked at a fixed base with every relocation
resolved. The sysroot carries freestanding headers, the compiler
runtime (`libtcc1.a`), a start shim (`flatstart.o`) and the
platform library (`libtinycplat.a`: machine control, interrupt
and exception handling, timers, serial ports, virtualization,
the security-monitor face and PCIe, behind C function and
callback interfaces).

- `riscv64-linux-gnu` is a compile target only; there is no
  riscv64 host package.
- iOS has no native package: code signing and the ban on executing
  runtime-generated code leave no path for runtime-delivered native
  binaries. On iOS, use the browser package.

**Run rule.** Compiling to a file works for every (host, target)
combination. Running a compiled program inside the host process
(`tcc_run`, `-run`) works only when the target is the host's own
platform; cross combinations refuse at the call site with an error
naming the combination. The browser is the same rule with the
browser as host: only `wasm32-wasi` output can run there. Note that
an in-process run executes the compiled program inside your own
process — its `exit()` and its crashes land on the host.

**Run modes and the image loader.** `tcc_run_mode` adds an
execution mode to running: in-process (what `tcc_run` does) or
subprocess — the program runs in a child process and the parent
reports how it terminated, exit code or the signal that killed
it, while the host stays alive. On Windows a subprocess run of a
state that registered host symbols goes through mirror transfer:
the host program is relaunched with its own command line
unchanged — the handshake rides in an environment variable — and
the relocated image is handed over in shared memory; the
relaunched instance takes over when it loads the library. The
`tinyc_image_*` loader loads an
executable file (ELF on ELF hosts, PE on Windows) itself —
segments, relocations, imports, initializers — and runs it with
the same two modes, without the system loader and without a
file being executed from disk; only position-independent images
are supported. Every package surface exposes both. Neither mode
is a security sandbox: a child process runs with the host's
credentials. Two loader limits are named rather than silent:
guest TLS is not supported (a manually loaded module is not
registered with the system dynamic linker, so no TLS block can
be allocated for it — an ELF image that needs one is rejected
with an error naming the TLS relocation; a PE image gets its
TLS callbacks but no loader-allocated TLS storage), and
in-process runs are serialized — a process must not run two
images in-process at the same time, while subprocess runs are
unrestricted.

## Bundled libraries

Every target sysroot bundles five C libraries, linked with the
ordinary `-l` spellings and needing nothing installed on the
machine — static archives in the native sysroots, side modules
in the wasm32 sysroot:

- `-lcurl` — libcurl 8.11.1: HTTP/HTTPS/WebSocket, with TLS
  via mbedTLS.
- `-lpcre2` — PCRE2 10.45: regular expressions (8-bit code
  units, no JIT).
- `-lmbedtls`, `-lmbedx509`, `-lmbedcrypto` — mbedTLS 3.6.2:
  TLS client and server, X.509, cryptography.
- `-lpqc` — post-quantum cryptography: ML-KEM (FIPS 203,
  parameter sets 512/768/1024) and ML-DSA (FIPS 204, parameter
  sets 44/65/87) through the PSA Crypto API in
  `<psa/crypto.h>`. The key types, algorithm identifiers and
  entry points are the PSA ones — `psa_encapsulate()` /
  `psa_decapsulate()` for ML-KEM, `psa_sign_message()` /
  `psa_verify_message()` and their `_with_context` forms for
  ML-DSA — and key pairs import and export in the PSA formats
  (the ML-KEM seed pair, the ML-DSA seed). The generic PSA
  entry points of `-lpqc` and of `-lmbedcrypto` are two
  providers of the same API with separate key stores: a
  program's ML-KEM and ML-DSA keys are managed by `-lpqc`.
- `-ltinycoro` — the ucontext coroutine surface:
  `getcontext`, `setcontext`, `makecontext` and
  `swapcontext` from `<ucontext.h>`, one interface on every
  target. Where the target's C library provides the four
  functions itself (the Linux and macOS targets) that is
  the implementation a program gets; where it does not
  (Android, Windows) the bundled implementation is used,
  and it rides in `libtcc1.a` there too, so a program using
  `<ucontext.h>` links with no flag at all. On wasm32 the
  implementation runs on the runtime's JSPI suspension and
  needs an engine with `WebAssembly.promising`; the first
  switch on an engine without it fails with a named error.
  The supported pattern is `makecontext` plus `swapcontext`
  with `uc_link`; a `getcontext` capture is not a
  setjmp-style re-entry point (see `<ucontext.h>`).

## Adding your own headers and libraries

Headers and libraries beyond the bundled set are given at use
time — local ones as real filesystem paths, used as-is; nothing
is copied or packaged:

- directories via `-I` / `-L` on the command line, or
  `tcc_add_include_path` / `tcc_add_library_path` in the API;
- a single header file by registering its parent directory;
- a single library file via `tcc_add_file`.

Any of these also accepts an `http://` or `https://` URL in
place of the local path. A URL directory serves lookups by name
underneath it — headers for `-I`, libraries for `-L` with `-l`,
with the same search order as a local directory. A URL file is
fetched and then treated exactly like the local file. What a
compilation needs is fetched before the compilation starts, by
include closure, so compiling itself never waits on the
network; the fetcher is part of the compiler binary and uses
the bundled libcurl with the bundled TLS stack, not any curl
installation on the machine. Fetched content is cached on disk
— in `$TINYC_URL_CACHE` when set, else in `tinyc/url` under the
platform cache directory (`$XDG_CACHE_HOME`, or `~/.cache`) —
and a resource already in the cache is not downloaded again.
A name a server answered 404 for is remembered in the cache
for a day, across processes, so repeated compilations do not
probe for it again. Two limits of the closure fetch: an include
name computed by macro expansion cannot be enumerated before
the compile, so such a header resolves only from local
directories and fails there with the usual not-found error;
and a zip package fetched as part of another package is not
unpacked further — packages are recognised at the add surface
only.

A fetched resource is either a single file or a zip package;
which one is decided by its content bytes, not by the URL. A
package is unpacked and its contents take part by form: its
directory joins the include and library search paths, source
files in it join the compilation in package order, and a
package whose payload is a program runs as that program under
`-run` / `tcc_run`, with the libraries it needs resolved
inside the package.

User paths are registered before the bundled sysroot and shadow it.
Each compilation assembles a fresh state, so a changed path list
takes effect on the next compile without restarting the process.
(In the browser package there is no real filesystem to point at;
files enter its virtual filesystem by content instead — see its
section below.)

## SIMD intrinsics

SIMD intrinsic headers ship as part of the compiler's bundled
header set: they sit in `lib/tcc/include/` of every target
sysroot — the compiler's default include path — in every package.
There is nothing extra to download and no `-I` to add; which
header to include depends only on the target being compiled for.

Every intrinsic name in these headers is a macro over a compiler
builtin that emits the real instruction. (The compiler has no
inliner, so a function form would cost a call per operation.)
The surface follows one rule: an intrinsic is provided only when
the target hardware has the instruction — nothing is emulated
by splitting a wider operation into narrower ones, and nothing
is substituted with scalar code.

### AArch64 — `arm_neon.h`

Targets: `aarch64-linux-gnu`, `aarch64-linux-android`,
`arm64-apple-darwin`.

```c
#include <arm_neon.h>
```

The ACLE NEON surface — 3,356 intrinsics over the standard
vector types (`int8x16_t`, `float32x4_t`, …): loads and stores
(plain, lane, and interleaving), arithmetic, logic, compare,
shifts, multiply-accumulate, widening and narrowing, conversion,
lane extract/insert and dup, table lookup, and reductions. NEON
is part of the AArch64 baseline, so the surface is available at
the default `-march`. The dot-product family (`vdotq_s32`,
`vusdotq_u8`, …) additionally requires DOTPROD, enabled with
`-march=armv8.2-a+dotprod` or a later baseline; using one
without the feature is a compile-time error naming the missing
feature.

Not provided — separate optional extensions outside this
surface: FP16 and BF16 arithmetic, the crypto extensions (AES,
SHA1, SHA256, PMULL), i8mm matrix multiply, FCMA complex
arithmetic, and the multi-register table-lookup forms.

### x86-64 — `immintrin.h`

Targets: `x86_64-linux-gnu`, `x86_64-w64-mingw32`,
`x86_64-linux-android`, `x86_64-apple-darwin`.

```c
#include <immintrin.h>
```

`immintrin.h` includes the per-extension headers below; each
can also be included on its own. 4,241 intrinsics in total.

| Header | Extension |
|---|---|
| `xmmintrin.h` | SSE |
| `emmintrin.h` | SSE2 |
| `tmmintrin.h` | SSSE3 |
| `smmintrin.h` | SSE4.1, SSE4.2 |
| `avxintrin.h` | AVX |
| `avx2intrin.h` | AVX2 |
| `fmaintrin.h` | FMA |
| `f16cintrin.h` | F16C |
| `avx512fintrin.h` | AVX-512F |
| `avx512bwintrin.h` | AVX-512BW |
| `avx512cdintrin.h` | AVX-512CD |
| `avx512dqintrin.h` | AVX-512DQ |
| `avx512vlintrin.h` | AVX-512VL |
| `avx512vbmiintrin.h` | AVX-512VBMI |
| `avx512vnniintrin.h` | AVX-512VNNI |

Which headers are usable follows the target feature level, set
with `-march` and reported by the predefined macros (`__SSE2__`,
`__AVX2__`, `__AVX512F__`, …): the default baseline exposes SSE
and SSE2; `-march=x86-64-v3` adds SSSE3, SSE4.1/4.2, AVX, AVX2,
FMA and F16C; `-march=x86-64-v4` adds the AVX-512 subsets.
Using an intrinsic whose extension is not enabled is a
compile-time error.

Not provided: MMX, AVX512BF16, AES-NI / PCLMUL / SHA, and later
extensions such as AVX512FP16, AVX-VNNI and AMX — an extension
that is not in the table has no intrinsics in these headers.

### RISC-V — `riscv_vector.h`

Target: `riscv64-linux-gnu`.

```c
#include <riscv_vector.h>
```

The RVV 1.0 intrinsic API in fixed-length form: 12,237
intrinsics. The header requires the V extension in `-march`,
for example
`-march=rv64gcv_zvl256b`. The vector types are fixed-size,
sized by the target's minimum vector length
(`__riscv_v_min_vlen`, from the `zvl<N>b` component of
`-march`; 128 when no `zvl` component is given), and the `vl`
argument of the standard API is the type's lane count — each
operation always covers the whole type. The surface spans the
type/LMUL matrix (mf8 through m8, integer and floating point):
unit-stride, strided and indexed loads and stores, arithmetic
and logic, multiply-accumulate, widening and narrowing,
floating-point operations and conversions, reductions, slides
and gathers, and mask operations. The variable-length
programming model of the standard API (polymorphic types whose
length is set at run time) is not provided; this is the
fixed-length form of the same API.

### WebAssembly — `wasm_simd128.h`

Target: `wasm32-wasi` (browser package).

```c
#include <wasm_simd128.h>
```

The WebAssembly SIMD128 intrinsic set over `v128_t`. The same
sysroot also carries wasm forms of `arm_neon.h`, `xmmintrin.h`
and `emmintrin.h`: subsets of the NEON and SSE/SSE2 surfaces
mapped onto v128 operations. These four headers ship in the
browser package's `wasm32-wasi` sysroot only; the native
headers above ship with the native packages.

### Guest stack size

Every target takes a link-time stack size:
`-Wl,-stack=<bytes>`, `-Wl,-stack-size=<bytes>` or
`-Wl,-z,stack-size=<bytes>`. The value is a size in bytes,
a positive multiple of 16, at most 1 GiB (1073741824); any
other value is an error. The default on every target is
1 MiB (1048576). Where the size lands depends on the
target's format:

- ELF (the linux-gnu and linux-android targets): the
  PT_GNU_STACK program header's p_memsz.
- PE (`x86_64-w64-mingw32`): the optional header's
  SizeOfStackReserve.
- Mach-O (the apple-darwin targets): the LC_MAIN load
  command's stacksize.
- `wasm32-wasi`: the module's laid-out stack span; a dylink
  module also records it in its metadata, where the loader
  reads it for the module's per-thread stack areas.

What a recorded size governs at run time is each platform's
own business: the wasm loader and the Windows loader size
stacks from it, while on Linux/glibc thread stack sizes
follow RLIMIT_STACK and the PT_GNU_STACK value is the
standard declaration of the requirement.

## Inline assembly

Two faces coexist. The GCC extended-asm face
(`asm ("..." : outputs : inputs : clobbers)`, AT&T syntax) is
unchanged. Beside it, the MSVC-style face takes bare
assembly text with no quotes and no operand substitution, in
the target assembler's own syntax (Intel syntax on x86_64):

```c
int y = x;
__asm {
    mov eax, y
    add eax, 5
    mov y, eax
}
__asm inc y
```

`__asm { ... }` holds one instruction per line; `__asm`
followed by a single instruction covers the one-line case.
Inside the construct, `;` starts a comment that runs to the
end of the line. Labels defined inside a block can be jumped
to from the same block and from later blocks in the function.
Which face an `__asm` belongs to is decided by what follows
the keyword: `(`, a string, or a `volatile`/`goto` qualifier
selects the GCC face; `{` or an instruction selects the
MSVC-style face. Neither face ever consumes the other's
input, and text written for one syntax is an error in the
other, never a silent reinterpretation.

On the `x86_64` target the operand model is memory-direct: a
bare C variable name is that variable's memory operand — a
local or parameter is its frame slot, a global is its symbol
(encoded RIP-relative, as on x64 generally). The default
operand size comes from the variable's C type; a
`BYTE`/`WORD`/`DWORD`/`QWORD PTR` qualifier overrides it, and
`lea` takes an address. Numbers are written as C literals
(`0x…`, decimal, character constants). An undefined name is a
compile error that names it.

Register convention of this face: `rax`, `rcx`, `rdx` and
`r8`–`r11` are free to clobber. When a block writes a
non-volatile register (`rbx`, `rbp`, `rsi`, `rdi`,
`r12`–`r15`), the compiler saves it before the block and
restores it after; the block itself never has to.

On the `aarch64` and `riscv64` targets the same face feeds
the block, instruction by instruction, to the target's own
assembler, but the operand model is a register snapshot,
because these instruction sets have no memory operands:
before the block, each C variable the block names is loaded
into an allocated register and the name in the text is
replaced by that register; after the block, every snapshot
is stored back to the variable's home. An array or struct
name stands for its address, loaded the same way and never
stored back. A name in an address context — a branch or call
target, the symbol operand of an address instruction —
stays a symbol, resolved by the assembler itself. The
compiler first scans the block for the register names the
text itself uses and never allocates a snapshot into one of
them; snapshots prefer callee-saved registers, and any
callee-saved register the block touches, by name or by
allocation, is saved before the block and restored after
it. The registers the snapshot machinery itself works
through — `sp` on both targets, `x29` on aarch64, `s0` on
riscv64 — may not be an instruction's destination in the
block.

The width a name is seen with follows its C type: on
aarch64 an 8-byte variable is seen as an `x` register, any
other integer as a `w` register, a `double` as `d`, a
`float` as `s`; on riscv64 an integer or pointer variable is
seen at full register width, a `double` in an `f` register
as `.d`, a `float` as `.s`. A block that contains a call may
not name a floating-point variable: no floating-point
register survives a call on either target, and the error
says so by name. Volatile and thread-local variables have
no snapshot form and are rejected by name.

The snapshot model's aliasing rule, stated plainly: for the
duration of the block, the snapshot is the variable. A store
through a pointer inside the block, or a write by a function
the block calls, changes the variable's memory but not its
snapshot, and the store-back at the end of the block
overwrites that memory with the snapshot's value. A block
that must observe such a write has to take the value through
a snapshot variable instead.

The implemented subsets of the two target assemblers bound
what the text may say, on this face exactly as on the GCC
face: the aarch64 assembler implements an integer subset —
no floating-point or SIMD instructions (a floating-point
snapshot can be carried through a block, not computed on),
no `adrp`, and fused condition-branch spellings (`beq`,
`bgt`, …) rather than `b.eq`; the riscv64 assembler takes
its standard syntax including dotted mnemonics (`fadd.d`,
`lr.w`), but `la`/`lla` and the `%hi`/`%lo` forms do not
take a symbol defined in the same translation unit, and a
bare symbol is not a load/store operand — a global's
address is taken through a C pointer variable instead.

Inline assembly is per-target by construction: a block is
assembled by the target's own assembler only, with no
cross-architecture or cross-syntax fallback. A register or
instruction name from another architecture is a compile
error that names the offending name, the architecture it
belongs to where that is recognized, and the current target.
The MSVC-style face is available on the `x86_64`, `aarch64`
and `riscv64` targets. The `i386` target rejects the
construct with an error naming the target, and
`wasm32-wasi` has no native assembly layer and does not
accept it either.

## Packages

The npm, Python, and Java packages share one internal layout:

```
<package root>/
├─ packaging-manifest.json     the (host, target) combinations inside
├─ natives/<host-triple>/toolchain/<target-triple>/tinyc[.exe]
└─ sysroot/<target-triple>/    one sysroot per target, shared by all hosts
```

The loaders resolve in the same order: detect the host triple
(`TINYC_HOST_TRIPLE` overrides detection), default the target to
the host (`TINYC_TARGET_TRIPLE` selects a cross target), then look
the combination up in `packaging-manifest.json`. A combination the
package does not contain fails with an error naming the host, the
target, and the combinations available.

### npm — `@xnetx/tinyc`

```
npm install @xnetx/tinyc
```

The native files ship in a per-host subpackage,
`@xnetx/tinyc-native-<host-triple>`, which npm installs
automatically as an optional dependency (the main package also
works standalone when it carries its own `natives/`). The binding
uses koffi.

```js
const tcc = require('@xnetx/tinyc');

const code = tcc.runCli(['hello.c', '-o', 'hello']);   // exit code
const [code2, output] = tcc.runCliCapture(['--version']);

const s = new tcc.State();
s.addIncludePath('/path/to/headers');     // local paths, used as-is
s.addFile('/path/to/libfoo.a');
s.compileString('int add(int a, int b){ return a + b; }');
const add = s.function('add', 'int', ['int', 'int']);
console.log(add(19, 23)); // 42
s.close();
```

IO options: `tcc.runCli(args, { io })` accepts `'capture'`,
`tcc.IO.file(path)`, `tcc.IO.callback({ out: fn })` (fn receives a
Buffer), or any Node `Writable`. Compile errors throw
`tcc.TinyCError` and are collected in `s.errors`.

#### Examples

The npm package ships five runnable examples in its
`examples/` directory — one per typical way of using the
compiler — and `examples/build-all.sh` compiles all five
against the installed package in one go. Full text in the
[npm package README](packages/npm/README.md#examples).

**01 — Compile and run C inside Node.js** (a `State` compiles
and runs `digest.c` in-process, linking PCRE2 and mbedTLS):

![Example 01: compiling and running C in-process from Node.js](packages/npm/examples/images/example-01-node-embedded.png)

**02 — The command line: build a native executable** (the
same source, built by the dual-form file as the `tcc`
command):

![Example 02: building and running a native executable](packages/npm/examples/images/example-02-cli-native.png)

**03 — Cross-compile for aarch64** (same source, same output
under `qemu-aarch64`):

![Example 03: cross-compiling for aarch64 and running it under qemu](packages/npm/examples/images/example-03-cross-aarch64.png)

**04 — A C program as a single JavaScript file** (compiled
by the WebAssembly compiler in the browser, run in a page):

![Example 04: a single-file JavaScript product running in a page](packages/npm/examples/images/example-04-browser-product.png)

**05 — Bare metal: a cpu-only (flat) program** (no operating
system underneath; the link places the target's service
image next to the binary, forming a deployment unit — the
image is a separate component, downloaded at exactly that
moment and not before):

![Example 05: a bare-metal payload, its deployment unit, and its serial output under qemu-system](packages/npm/examples/images/example-05-flat-virt.png)

### Python — `tinyc`

```
pip install tinyc
```

Wheels are published per host platform tag (`manylinux` x86_64 /
aarch64, `win_amd64`, `macosx` arm64 / x86_64); each wheel carries
that host's target variants. The binding is `ctypes` only — no
extra native components.

```python
import ctypes, tinyc

code = tinyc.run_cli(["hello.c", "-o", "hello"])      # exit code
code, output = tinyc.run_cli_capture(["--version"])   # captured output

with tinyc.State() as s:
    s.add_include_path("/path/to/headers")     # local paths, used as-is
    s.add_file("/path/to/libfoo.a")
    s.compile_string("int add(int a, int b){ return a + b; }")
    add = s.function("add", ctypes.c_int, ctypes.c_int, ctypes.c_int)
    assert add(19, 23) == 42
```

IO options: `tinyc.run_cli(args, io=...)` accepts `"capture"`,
`tinyc.IO.file(path)`, `tinyc.IO.callback(out=my_fn)` (my_fn
receives `bytes`), or any binary file object. Compile errors raise
`tinyc.TinyCError` and are collected in `s.errors`.

### Java — Jar

The server-side Java package is a single Jar using the Panama FFM
API (JDK 22 or newer; run with `--enable-native-access=ALL-UNNAMED`).
No JNI and no extra native libraries — the binding is pure Java.
On first use the Jar extracts its native files and sysroots to
`~/.cache/tinyc-java/<version>/` and reuses that directory
afterwards. Classes live in the `tinyc` package.

```java
try (TccSession s = TinyC.newSession()) {
    s.setOutputType(TinyC.TCC_OUTPUT_MEMORY);
    if (s.compileString("int add(int a, int b) { return a + b; }") != 0) {
        throw new IllegalStateException("compile failed");
    }
    s.relocate();
    MemorySegment fn = s.getSymbol("add");
    // call it through a MethodHandle from TinyC.functionHandle(...)
}

int rc = TinyC.runCli("-o", "hello", "hello.c");   // exit code
```

IO is the `TccIO` interface (`writeOut` / `writeErr` / `readIn`,
byte-oriented), with ready-made stdio, stream-adapting, and
capturing implementations.

### Android — AAR

The Android package is an AAR carrying `libtinyc.so` (the dual-form
kernel with a JNI entry) per ABI — `arm64-v8a` ↔
`aarch64-linux-android`, `x86_64` ↔ `x86_64-linux-android` — plus
the toolchain and bionic sysroot as assets. On the device, host and
target are the same Android platform.

```gradle
dependencies {
    implementation files('libs/tinyc-android-release.aar')
}
```

```java
TinycAssets.Paths paths = TinycAssets.init(context);  // once: extracts assets to filesDir

try (Tinyc t = Tinyc.create(paths)) {
    t.setOutputType(Tinyc.OUTPUT_OBJ);
    t.addIncludePath("/data/user/0/com.example/files/mylib/include");
    t.compileString("int answer(void) { return 42; }");
    t.outputFile(new File(dir, "answer.o").getAbsolutePath());
}

int rc = Tinyc.runCli("-o", outPath, "-I", includeDir, sourcePath);
```

IO is `TinycIO` (streams or byte-chunk callbacks). Dynamic addition
works as everywhere else, with paths pointing at real files inside
the app sandbox.

### Browser — `tinyc-web`

The compiler built to WebAssembly, one module per target, with a
JavaScript glue layer and a virtual filesystem. The host is the
browser itself.

```
npm install tinyc-web
```

```js
import { loadTinyc } from 'tinyc-web';

const tinyc = await loadTinyc({ target: 'x86_64-linux-gnu', sysroot: true });
await tinyc.addFile('/src/main.c', 'int main(void) { return 0; }');
tinyc.callMain(['-c', '/src/main.c', '-o', '/out/main.o']);
const bytes = tinyc.exportFile('/out/main.o');   // Uint8Array
```

It also ships as a single classic script, `tinyc-web.js`, defining
the global `TinycWeb` with the same API — usable straight from a
CDN:

```html
<script src="https://cdn.jsdelivr.net/npm/tinyc-web@0.1.0/tinyc-web.js"></script>
```

Only the requested target's module is fetched, lazily. Files are
managed by content: write with `addFile` / `addFileSync` /
`addFileFromUrl`, read with `readFile` / `readTextFile`
(`exportFile` / `exportBlob` for compiled products), list with
`listFiles(prefix)`, delete with `removeFile` / `clearFiles()`;
`await tinyc.whenIdle()` is the point where queued writes have
been persisted. File contents persist in IndexedDB (one database
per target); only a path index and a small content cache stay in
memory. The compiler module's own filesystem is WasmFS: inside a
Web Worker its working set is mounted on OPFS, the browser's
on-disk origin-private filesystem (`tinyc.fsBackend === 'opfs'`);
in a page context it stays in memory (`'memory'`).

Running follows the run rule with the browser as host: only the
default target, `wasm32-wasi`, produces output the browser can
execute. `tinyc.runWasmFile(path, options)` runs a product already
in the virtual filesystem; `state.run(...)` and
`callMain(['-run', ...])` go through the same runner. All other
targets compile to files, and run requests for them are rejected
with `TinycRunNotSupportedError`; `tinyc.canRun` reports which
case an instance is in. Programs that import symbols beyond the
built-in WASI and libc shims receive them from JavaScript functions
registered as shims (`registerShim` / `registerShims`, per run,
per instance, or package-global). A `TinycWorker` interface
(`tinyc-web/worker`) runs an instance inside a Web Worker. On a
state, `setOptions` accepts a compiler-style option string: the
path, define and library options (`-I`, `-isystem`, `-L`, `-B`,
`-D`, `-U`, `-l`) act through the state's own methods — a `-l`
name is added when the state forms its product — the output-form
options `-c`/`-shared` select the state's output type, and `-o`,
`-E`, `-r` and input files throw, naming the surface that carries
the intent; every other option is forwarded to the native option
parser.

### Tools: `tinyc-tools`

Alongside the five ecosystem packages, each release carries one
standalone archive, `tinyc-tools-<version>.tar.gz`, holding the
tool libraries. They are libraries, not programs: each is a
public header plus a prebuilt archive per target, consumed by
linking it into your own program, whose IO callbacks move the
bytes (the deployment library never touches a filesystem
itself).

- `include/tinycdeploy.h` + `lib/<target>/libtinycdeploy.a`:
  the deployment surface. It lays out a bootable disk image
  (GPT, an EFI system partition holding the UEFI stub, the
  payload and the service image, and a data partition) from
  caller-supplied sources, byte-identical for the same inputs
  on every host. Archives are built for all twelve targets.
  The matching UEFI stubs, built from the in-tree stub
  sources, are in `assets/` (`BOOTX64.EFI`, `BOOTAA64.EFI`).
- `include/tinycelfman.h` + `lib/<target>/libtinycelfman.a`:
  the ELF dependency-closure manifest surface. It walks a
  root ELF object and its DT_NEEDED closure with the dynamic
  linker's search rules and emits a manifest fragment giving
  each file's SHA-384. Archives are built for the eight
  hosted targets and wasm32-wasi. The three flat targets
  (`*-none`) carry no elfman archive: the surface needs
  `memchr`, `qsort`, `strchr`, `strcmp`, `strlen` and
  `strrchr`, which the flat runtime archives do not provide,
  so a flat consumer's link would not close.
- `src/sevramfs.c`, with `src/tinycsha384.c` and
  `src/tinycsnp-ld.c`: the SEV ramfs tool ships as source,
  in the form it is used: compile the two support sources
  with the target compiler, then run the tool through it
  (`tcc -run sevramfs.c`, with `include/` on the include
  path). It generates the measured ramfs manifest, injects
  it into a ramfs image, and measures images.
- `assets/service-<arch>-peer-none.img` +
  `assets/peerplan-<arch>.bin`, one pair per flat
  architecture (`x86_64`, `aarch64`, `riscv64`): the peer
  seat's service image and the partition plan the entry
  stub partitions the machine by. The two are produced by
  one build of the service image and belong together: the
  plan embeds the footprint of its own build's kernel.
  Hand the pair to the deployment surface as the image's
  service-image and peer-plan sources and the stub starts
  the service Linux beside the payload, co-resident, on
  its own CPUs. (The service images the component
  downloads fetch for the nested seat are a different
  build and carry no plan; the stub refuses them in this
  seat.)

`tools-manifest.json` lists every file in the archive with
its SHA-256, so the contents can be checked against the
manifest after download. Its `peer_pairs` section also
registers each peer pair with the kernel footprint its
plan declares; the package's verify step
(`packaging/tools_package.py verify`) re-derives the
footprint from each image's own kernel header and fails,
naming the pair, when a plan does not belong to its
image.

## Known limitations

- **macOS, dynamically added libraries:** TCC can only load object
  files and archives it produced itself. A `.o` produced by clang /
  Xcode is rejected with `unrecognized file type`, and the BSD
  archive index (`__.SYMDEF`) in a clang-produced `.a` is not
  understood, so its members are not pulled in. System libraries
  are not affected.
- **Browser, page context:** the module filesystem backend is
  memory there; the OPFS on-disk backend is available in Web
  Workers only. (The package's own virtual filesystem persists to
  IndexedDB in both contexts.)
- **Standard input as source:** naming `-` as the input file reads
  the process's real stdin; that path does not go through TCCIO's
  `read_in`.

## Building from source

```
bash build.sh            # full target matrix -> build/dist/<target>/
bash build.sh host       # host variants (target == host) -> build/dist-host/
bash tests/run_all.sh    # kernel, IO, matrix, and package tests
```

Each target lands in `build/dist/<target>/` with this layout:

```
bin/tinyc          dual-form file (bin/tcc is a symlink to it)
include/           libtcc.h, tinyc_io.h
lib/tcc/           libtcc1.a and TCC's builtin headers (lib/tcc/include/)
manifest.json      target, ISA baseline, outputs, file locations
```

Each package has its own build entry and README under
`packages/<name>/`. Building the browser package additionally
requires an activated Emscripten SDK (`emcc` on `PATH`).

## License

LGPL-2.1-or-later, the license of TCC itself.
