# tinyc-web

**English** | [简体中文](README.zh-CN.md)

TinyC (TCC) for the browser: the compiler built to WebAssembly, with a JavaScript glue layer, a virtual filesystem, and a Web Worker interface.

## Build prerequisite

Producing the WASM modules requires an activated Emscripten SDK (`emcc` on `PATH`). `./build.sh` checks for `emcc` and stops with an error if it is missing; it installs nothing.

A TCC build has exactly one code generation target, so the package carries one WASM module per target and flavor, built by one `build.sh` run per combination:

```
TARGET=x86_64-linux-gnu ./build.sh   # emits tcc-x86_64-linux-gnu.tinyc.js (the shipped asset envelope)
TARGET=aarch64-linux-gnu ./build.sh  # emits tcc-aarch64-linux-gnu.tinyc.js
TARGET=x86_64-linux-gnu OPFS_FLAVOR=1 ./build.sh  # emits tcc-x86_64-linux-gnu-opfs.tinyc.js, the OPFS flavor
```

Each module exports the libtcc `tcc_*` API plus a main entry (`tinyc_main` where the kernel provides it, otherwise `main`; the glue prefers `tinyc_main` and falls back to `main`). The eleven general targets compile the upstream TCC tree. The `wasm32-wasi` module is built from the project's own WebAssembly code generation backend (the `wasm-backend/` tree at the repository root): that branch of `build.sh` assembles the upstream tree with the backend's `wasm-gen.c` / `wasm-link.c` sources and its patches, then compiles it with emcc like every other target.

The glue layer (`index.mjs`, `worker.mjs`) is complete without the WASM build: the compiler module comes from the per-target asset envelope — retrieved directly, or through an async `loadModule(target, files)` loader that returns the envelope's content (its text or its bytes) for the package to parse and build the module from — and the test suite exercises the glue against a mock native module supplied through an internal test seam.

## Targets

```js
import { loadTinyc } from 'tinyc-web';

const tinyc = await loadTinyc({ target: 'x86_64-linux-gnu', sysroot: true });
```

Supported targets — the same set as the native target matrix, plus `wasm32-wasi`, the browser's own host format. There are no browser-only targets and no native-only targets:

| target | output | run in browser |
|---|---|---|
| `wasm32-wasi` (default) | WebAssembly (WASI) | yes |
| `x86_64-linux-gnu` | Linux x86-64 ELF | no |
| `aarch64-linux-gnu` | Linux AArch64 ELF | no |
| `riscv64-linux-gnu` | Linux RISC-V 64 ELF | no |
| `x86_64-windows` | Windows x86-64 PE | no |
| `aarch64-linux-android` | Android AArch64 ELF (bionic) | no |
| `x86_64-linux-android` | Android x86-64 ELF (bionic) | no |
| `arm64-apple-darwin` | macOS arm64 Mach-O | no |
| `x86_64-apple-darwin` | macOS x86-64 Mach-O | no |
| `x86_64-none` | x86-64 flat binary image (freestanding, no OS) | no |
| `aarch64-none` | AArch64 flat binary image (freestanding, no OS) | no |
| `riscv64-none` | RISC-V 64 flat binary image (freestanding, no OS) | no |

The target's module ships as one asset envelope file (`tcc-<target>.tinyc.js`: the glue source plus the module bytes) and is loaded lazily — only the requested target's envelope is retrieved, and at most once per page. Instances of different targets coexist; each instance has its own virtual filesystem and its own sysroot manifest (`sysroot-manifests/<target>.json`; the top-level `sysroot-manifest.json` is the default target's manifest). An unknown target is rejected with the supported list.

`sysroot: true` loads the target's bundled header set (TCC's own headers — `float.h`, `stdarg.h`, `stddef.h`, `stdbool.h`, `tcclib.h` — plus the target's libc header tree, the same tree the native builds bundle) into the virtual filesystem under `/sysroot/include` and registers it as an include directory. A custom manifest can be passed as `{ manifest, baseUrl }`.

The sysroot also carries the target's link inputs under `/sysroot/lib`: `libtcc1.a` (the compiler runtime) plus, per target, the platform's C runtime startup objects and a stub shared library for each system library (ELF targets), import definition files (Windows), or a text-based stub (Darwin) — provenance and licenses are listed in `sysroot-lib/README.md`. A hosted link (the default for every target but `wasm32-wasi` and the `-none` targets) therefore produces a dynamically linked program: the product names the platform's own libraries — `libc.so.6`/`libm.so.6`, the bionic libraries, `msvcrt.dll`/`kernel32.dll`, `libSystem` — and the platform's loader and libraries serve it at run time. The `-none` targets carry the platform library (`libtinycplat.a`) and the flat start shim (`flatstart.o`) instead of a libc: their link is freestanding and produces a flat binary image.

Target-specific manifest facts:

- The Android manifests describe the bionic sysroot layout of the native Android builds: `libc: "bionic"`, `androidApi: 30`, and `dynamicLinker: "/system/bin/linker64"` (the interpreter of 64-bit Android ELF products).
- The Darwin manifests carry TCC's own headers plus the package's Darwin header set — the same headers the native builds bundle. The full macOS SDK headers are license-restricted and are not distributed with the package; the manifest marks this as `systemHeaders: "user-sdk"`, and SDK headers beyond the bundled set are supplied by adding them to the virtual filesystem and registering their directory (see *Virtual filesystem and adding files*). Darwin targets compile to files only; a Mach-O product needs a code signature to run on Apple Silicon — at least an ad-hoc signature — wherever it was compiled.

## Output formats

The output file formats a target can produce are the same in every package and on every platform. Each target's manifest carries them in its `outputs` field; the full table:

| family (targets) | exe | obj | shared | ar |
|---|---|---|---|---|
| ELF (`*-linux-gnu`, `*-linux-android`) | ELF executable, no extension | ELF relocatable `.o` | ELF shared object `.so` | ar archive `.a` |
| PE (`x86_64-windows`) | PE executable `.exe` | COFF object `.o` | PE DLL `.dll` | ar archive `.a` |
| Mach-O (`*-apple-darwin`) | Mach-O executable, no extension | Mach-O object `.o` | Mach-O dylib `.dylib` | ar archive `.a` |
| flat (`*-none`) | flat binary image `.bin` | ELF relocatable `.o` | — | ar archive `.a` |
| WebAssembly (`wasm32-wasi`) | — | — | — | module: WebAssembly `.wasm` |

## Running: wasm32 only

Compiling to a file works for every target. Running does not: the compiler's host platform in a browser is WebAssembly itself, so only the `wasm32-wasi` target's output can run here — the produced module is instantiated and executed by the browser.

For every other target, the glue layer rejects run requests up front with `TinycRunNotSupportedError`, before anything reaches the native module:

- `tinyc.callMain(['-run', ...])` throws;
- `state.run(...)` throws.

`instance.canRun` reports whether the instance's target can run.

### How a wasm32 run works

A WebAssembly module cannot instantiate another WebAssembly module from inside itself — instantiation is a host capability. So running never goes through the compiler module: the glue layer takes the compiled product's bytes and instantiates them itself with the WebAssembly API:

- `state.run(args, options)` writes the product to a file in the virtual filesystem (`options.outputPath`, default `/a.out`), reads the bytes back and runs them; the WASI argv is `[outputPath, ...args]`.
- `tinyc.callMain(['-run', src, ...progArgs])` first compiles `src` to `/a.out` through the exported main (the native main never sees `-run`), then runs the product with WASI argv `[src, ...progArgs]`.
- `tinyc.runWasmFile(path, options)` runs a product already stored in the virtual FS — compiled to a file earlier, or placed there with `addFile` — without recompiling and without the bytes crossing the API: an exe product runs through the same runner and shim stack as the two paths above, and a dylink product runs as the main module of a fresh process, with the libraries it needs resolved from the virtual FS; either way the result is the run's exit code (a promise for a dylink product, and for an exe product that imports the async transport shims), and the instance's registered shims apply.

Entry conventions: with no `options.entry`, an exported `_start` is called (command style) and the result is `{ exitCode }`; a standalone product that exports `main` but no `_start` — the shape of TCC's wasm32 executable output — is entered at `main(0, 0)` instead, and main's return value is the result; with `options.entry`, that export is called with `options.callArgs` (default `options.args`) and its return value is returned as-is (function style). `state.run` returns the exit code, or the entry's return value.

Execution modes: `state.run(args, { mode })` takes the same two modes as the native run interfaces. `'in-process'` (the default) is the execution described above, in the current JS context. `'subprocess'` executes the same product bytes in a dedicated Worker — a fresh `TinycWorker` on this package's worker entry, terminated when the run ends — and returns a promise of a status object `{ kind: 'exited', exitCode }`. A guest failure that kills the worker-side run (a WASM trap, an instantiation error) rejects the promise with that error: the browser has no signal to report, so there is no `'signaled'` status here. Neither mode is a security sandbox.

The instance gets a minimal WASI shim (`wasi_snapshot_preview1`): `fd_write`, `fd_read`, `fd_close`, `fd_seek` (the stdio descriptors are not seekable: `ESPIPE`), `fd_fdstat_get`, `args_get`, `args_sizes_get`, `environ_get`, `environ_sizes_get`, `clock_time_get`, `random_get`, `sched_yield`, and `proc_exit`. `fd_write` output on fd 1/2 is routed to the run's IO as `Uint8Array` chunks. `proc_exit` never terminates the host: the shim throws, the runner catches it, and the code becomes the run's exit code.

## Runtime shims: the default libc

A C program compiled to wasm32 imports the libc functions it uses, and there is no libc archive to link in this package. Every run therefore also gets the default shim library (`runtime-shims.mjs`) as imports under the module name `env`, implemented in JS against the instance's linear memory:

- memory/string: `memcpy`, `memmove`, `memset`, `memcmp`, `strlen`, `strcpy`, `strncpy`, `strcat`, `strncat`, `strcmp`, `strncmp`, `strchr`, `strrchr`, `strstr`, `strdup`
- allocation: `malloc`, `calloc`, `realloc`, `free`
- stdio: `printf`, `fprintf`, `vprintf`, `vfprintf`, `sprintf`, `vsprintf`, `snprintf`, `vsnprintf`, `puts`, `putchar`, `fputs`, `putc`, `fputc`, `fwrite`, `fread`, `fgetc`, `getchar`, `ungetc`
- stdlib: `exit`, `abort`, `atexit`, `atoi`, `atol`, `atoll`, `atof`, `strtol`, `strtoul`, `strtoll`, `strtoull`, `strtod`, `strtof`, `abs`, `labs`, `llabs`, `rand`, `srand`, `getenv` (returns NULL), `system` (returns -1)
- ctype: `isalpha`, `isdigit`, `isspace`, `isalnum`, `isupper`, `islower`, `ispunct`, `iscntrl`, `isxdigit`, `isblank`, `isprint`, `isgraph`, `tolower`, `toupper`
- math: `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `exp`, `log`, `log10`, `pow`, `sqrt`, `floor`, `ceil`, `fabs`, `round`, `trunc`, `fmod` (the JS `Math` functions)
- time: `time` (seconds from `Date.now()`), `clock`, `difftime`

Details that matter:

- **Timing.** Import functions are created before the instance exists, so they never capture the memory: they read it through a holder on every call. The glue fills the holder right after instantiation, before any entry point runs, so the memory is always in place when a shim is called.
- **Allocator.** `malloc` and friends are a first-fit free-list allocator (with block splitting) over the region starting at `heapBase` (default 65536, overridable per run); it grows the memory when it runs out. If the module exports its own `malloc`, the shim forwards allocation calls to the module's allocator instead and the internal one never touches the heap — exactly one allocator is ever in play.
- **stdio.** The printf family parses the format string in JS, reading it and the arguments from linear memory. Variadic arguments are read from the region the `va_list` points to, in order, each at its natural alignment: i32/pointers in 4-byte slots, i64/f64 in 8-byte slots aligned to 8. Supported: flags `- + space # 0`, width and precision (including `*`), length modifiers `hh h l ll z j t`, conversions `d i u x X o c s p f F e E g G a A n %`. Output is routed to the run's IO as bytes; a `FILE*` stream value of 2 goes to `err`, any other value to `out`. `fread`/`fgetc` read the run's stdin (`options.stdin`, then `io.in()` chunks).
- **exit.** `exit(code)` runs `atexit` handlers when the module exports its indirect function table (`__indirect_function_table`) — handlers are table indices and only callable through it — then unwinds as `{ exitCode: code }`, like `proc_exit`. `abort()` unwinds with exit code 134.

### libtcc1 helpers

TCC's runtime support library (`vendor-tinycc/lib/`) was checked symbol by symbol against what a wasm32 target can emit. Almost none of it needs JS shims, for the reasons below; the one exception is a family of `libtcc1.c` helpers that does surface as imports.

- `libtcc1.c` conversions — the float conversions `__floatundisf/df/xf`, `__fixunssfdi`, `__fixsfdi`, `__fixunsdfdi`, `__fixdfdi`, `__fixunsxfdi`, `__fixxfdi`: wasm32 has native float↔i64 conversion instructions (and long double is f64 on this target), so the code generator emits instructions — saturating `trunc_sat` for float→integer — not calls. This version's `lib/` tree contains no `__tcc_cvt_*` symbols; the conversion helpers are the `__fix*`/`__float*` family above.
- `libtcc1.c` division and shifts — `__divdi3`, `__moddi3`, `__udivdi3`, `__umoddi3` (long long division and modulo) and `__ashldi3`, `__ashrdi3`, `__lshrdi3` (long long shifts by a variable count): these the code generator does emit as calls, and they appear in the compiled module as `env` imports. The target ships no libtcc1 and the package provides no default shim for them, so a program using long long division, modulo, or a variable-count long long shift fails to instantiate with `TinycMissingImportError` naming the helper; registering a JS implementation under that name as a custom shim (below) is the fix. Constant-count long long shifts are inlined by the code generator and need no helper.
- `builtin.c` — the `__tcc_builtin_*` family (`ffs`, `clz`, `ctz`, `popcount`, `parity`, …): wasm has native `clz`/`ctz`/`popcnt` instructions; code generation handles them.
- `va_list.c` — `__va_arg`: on the wasm target a va_list is a pointer into a memory argument area and `va_arg` is pointer advancement done by the code generator.
- `alloca.S` — `alloca`/`__alloca`: wasm alloca adjusts the stack-pointer global in generated code.
- `stdatomic.c` / `atomic.S` — the `__atomic_*` family: the C source is compiled by the wasm backend like any other C file when a program uses `<stdatomic.h>`; in single-threaded wasm the operations reduce to plain loads and stores. No host imports are involved.
- `bcheck.c` — the `__bound_*` family: emitted only in `-b` bounds-checking mode, and the implementation depends on mmap, signals and pthreads. Not provided.
- `runmain.c` — `_runmain`, `__run_on_exit`, `on_exit`, `atexit`, `exit`: the native `-run` support file. In the browser path the glue invokes `_start` directly, and `exit`/`atexit` semantics come from the libc shims above.
- `armeabi.c` (`__aeabi_*`), `lib-arm64.c`, `tcov.c`: ARM-target helpers and the coverage runtime; not applicable to wasm.

## Custom shims

Programs that import symbols outside the WASI shim and the default libc — a host API, a peripheral, anything — get them from JS functions registered as shims. A shim is called as `fn(ctx, ...cArgs)`:

- `ctx.memory()` / `ctx.u8()` — the instance's linear memory and a `Uint8Array` view of it;
- `ctx.readCString(ptr)`, `ctx.writeCString(ptr, str)` (writes the UTF-8 bytes plus a NUL terminator, returns the byte count including the NUL), `ctx.readBytes(ptr, len)`, `ctx.writeBytes(ptr, bytes)` — memory helpers;
- `ctx.io` — the run's byte IO (`out`/`err` taking `Uint8Array`, optional `in()`).

C arguments arrive in their wasm types: i32/f32/f64 as numbers, i64 as `BigInt`; the return value goes back the same way, so an i64 result must be returned as a `BigInt`. The JS function declares no signature — the engine coerces the arguments and the return value to the import type the module itself declares.

Registration exists at three levels. For the same import, the higher level wins; within one level, a later registration replaces an earlier one:

1. **Per-run** — `state.run(args, { shims: { name: fn } })`; `callMain(['-run', ...], { shims })` and `tinyc.runWasmFile(path, { shims })` take it the same way.
2. **Instance** — `tinyc.registerShim(name, fn)`, `tinyc.registerShims({ ... })`, `tinyc.unregisterShim(name)`; applies to every later run through that instance.
3. **Package-global** — `registerGlobalShim(name, fn)`, `registerGlobalShims({ ... })`, `unregisterGlobalShim(name)`; applies to every later instance.

Below all three sit the default libc shims and the WASI shim. Above all three sits `options.imports`, merged into the import object as-is (the raw escape hatch — it can also supply non-function imports such as a memory). A registration key is a bare name (module `env`) or `"module.name"` for any other import module — including `wasi_snapshot_preview1`, whose built-in entries can be overridden the same way.

**Missing imports.** Before instantiation, the runner lists the module's required imports (`WebAssembly.Module.imports`) and diffs them against the assembled import object. Anything missing throws `TinycMissingImportError` — with the full `module.name` list on `err.missing` and the registration routes in the message — instead of the engine's raw `LinkError`. Registering the named symbols is the fix.

## Getting compiled products out

Compilation products are files in the virtual filesystem, for every target (object files, executables, libraries, Windows PE files). For the native targets the product bytes are the deliverable, and `exportFile` / `exportBlob` read them out:

```js
const bytes = tinyc.exportFile('/out/prog.exe');  // Uint8Array
const blob = tinyc.exportBlob('/out/prog.exe');   // Blob, e.g. for a download link
```

A wasm32 product is different: its file forms — the dylink unit, a bare wasm module, an object file, an archive — are intermediates only this package's loader can consume, so on a wasm32 instance `exportFile` / `exportBlob` / `exportFileAsync` refuse them by name and point at the finished forms a wasm32 product leaves in: the runnable JS bundle for a main product, the complete side module file for a library (below). A finished product file that sits in the virtual FS as a file reads out like any other file. Ordinary data files in the virtual FS read out through `exportFile` on every target, wasm32 included.

### Runnable JS products (wasm32)

A wasm32 product leaves as a single JavaScript file — a main product as a runnable bundle, a library as a complete side module file:

```js
const text = await tinyc.exportRunnableJs('/out/prog.tinyc.js');
```

The file carries a product runtime, the toolchain units of the product's own closure (see below) and the product's compiled bytes (base64), and defines the global `TinycProduct`. Which runtime it carries follows the product's own surface, decided at export time: a product that reaches for the process machinery — a dylink unit, an embedded library unit, or an import only a process serves (the pthread surface, the dlfcn names, a library unit's symbols) — carries the process runtime and the thread worker's script; a product that reaches for none of it carries the standalone runtime, which runs it on the standalone run path and carries neither the process group nor the thread worker text. It does not start on load; the embedding page enters the program with one call:

```html
<script src="./prog.js"></script>
<script>TinycProduct.run();</script>
```

`run(options)` returns a promise of the exit code. `options` takes `args` (default: the program name), `env`, `stdin`, `io` (a text IO partial; the default is the console), `baseUrl` (default: the directory of the script that loaded the file) and `shims` / `imports` — the per-run shim surface of *Custom shims* below, for a program that imports host functions the file itself does not carry. The process runtime is the package's own process machinery — the same WASI and socket shims, thread machinery, synchronization primitives and dylink loader that run products inside the package — and it is all inside the file: a product runs standalone, with no reference back to the compiler package. The standalone runtime runs its product with the standalone run path's layers — the WASI shim, the bundled `libtcc1` unit's exports and the default libc shims.

Threads follow availability in the process form. Where the environment provides the real tier's conditions (a `Worker` constructor, a constructible `SharedArrayBuffer`, cross-origin isolation), the process runs the real thread tier, spawning its thread workers from the worker script text the file itself carries, through a Blob URL. Where it does not — a `file:` page, a non-isolated page — the process runs the simulated tier. A standalone-form product has no thread machinery and reports the simulated tier. `TinycProduct.getLastRunTier()` reports the tier the last run actually used (`'real'` or `'simulated'`); the choice is the environment's, never a silent property of the file.

A product file carries its own runtime: the toolchain units of the product's own needed closure are embedded in the file — `libtcc1` when the product's code imports its helpers, and the toolchain units its needed list names (`TinycProduct.info().bundled` lists the embedded units; a bundled unit's SIMD variant travels with it). The default libraries a guest links with `-lcurl`, `-lpcre2`, `-lmbedcrypto`, `-lpqc` or `-ltinycoro` are statically linked into the product's body at compile time, the way a native product carries its default libraries. A toolchain unit the closure uses but the sysroot cannot provide fails the export naming it.

The user's own libraries are never embedded in a product file. A main product's needed list (`TinycProduct.info().needed`) declares them by name: at run time the product's runtime loads each from the product's own directory, and follows the side module's own needed list in turn. A library the program only reaches through `dlopen` while it runs is declared nowhere — the runtime loads it from the same directory by the dlopen name. Place the product's side module files beside the product file; the set runs from that directory alone.

A side module product (compiled with `-shared`) leaves through the same export as a complete side module file — the same finished form with the library identity: a product runtime, the toolchain units of its own closure embedded (its own runtime, which no host supplies on its behalf), its own unit, and a trailer registering it with its identity. It is loaded by name, by a main product's needed list or its `dlopen` call. Its needed list names the user's other side modules — peer files that stay independent files beside it, loaded by name in turn. No product file embeds another product file.

A product's identity is decided at link time, the way a native link decides it, and is recorded in the file (`TinycProduct.info().identity` reports it). A plain executable has the exe identity and a plain `-shared` library the library identity; linking with `-rdynamic` gives the product the dual identity — the same choice `-rdynamic` makes for a native executable, whose symbols the dynamic linker can then reach. The identity governs both uses of the file. `TinycProduct.run()` enters a product as a program: it refuses a pure library by name, and refuses a product whose module exports no main entry point by name; a dual-identity product runs in whichever posture it was linked. Loading a product as a library — as a needed entry, through a guest's `dlopen`, or through the host surface below — refuses a pure executable by name; a dual-identity product loads in either posture. A load runs the module's initializers only and never runs its main, whichever posture the file was linked in — the semantics of `dlopen` on a native PIE executable.

The host page also loads product files as libraries directly, through the dl series on `TinycProduct` — the host counterpart of the guest's `dlopen` family, working by file name rather than bytes:

```js
const handle = await TinycProduct.dlopen('libanswer.tinyc.js');
const answer = TinycProduct.dlsym(handle, 'answer');
answer();                       // 42
TinycProduct.dlclose(handle);   // 0
TinycProduct.dlerror();         // the last failure's text, or null
```

`dlopen(file)` resolves the file beside the product (or at the URL given), loads it together with the user libraries its needed list declares, and resolves with an opaque handle — or with `null`, the reason waiting in `dlerror()`. `dlsym(handle, name)` returns a callable for a function export, the address for a data export, or `null` with the reason in `dlerror()`. `dlclose(handle)` drops the caller's reference and returns 0 (−1 with the reason in `dlerror()`); a callable obtained from a module whose last reference closed refuses to run. The loads share one loader process in the page, created with the first `dlopen` call's options (`io`, `shims`, `imports`, `baseUrl`).

## Usage

### Script tag

The package also builds as a single classic-script file, `tinyc-web.js`, which defines the global `TinycWeb` with the same API as the module build; `TinycWeb.loadTinyc` is the entry point. From the npm package via a CDN:

```html
<script src="https://cdn.jsdelivr.net/npm/tinyc-web@0.1.0/tinyc-web.js"></script>
<script>
  (async () => {
    const tinyc = await TinycWeb.loadTinyc();
    tinyc.compileString('int answer() { return 42; }');
  })();
</script>
```

The per-target native files are not inside the bundle: for the requested target, the asset envelope `tcc-<target>.tinyc.js` is retrieved through the package's transport (fetched as text, or injected as a script in a `file:` context), resolved relative to the bundle file's own URL — with the CDN address above it comes from the same `tinyc-web@0.1.0` package prefix automatically. When self-hosting, place `tcc-<target>.tinyc.js` in the same directory as `tinyc-web.js`. `loadTinyc({ baseUrl })` resolves it against a different directory. The sysroot manifests are inlined in the bundle, so no JSON files are fetched for them.

The sysroot envelopes are not inside the package either: since the on-demand packaging change, the published package carries no `sysroot/` directory. Each target's sysroot envelope (`sysroot-<target>.tinyc.js`, with its content stamp `sysroot-<target>.stamp.tinyc.js`) is a separate file of the matching GitHub Release, and only the requested target's envelope is ever retrieved. A deployment either places the envelope files in a `sysroot/` directory next to the package — the default base URL `./sysroot/` finds them there — or serves them from another location and passes it as `loadTinyc({ sysroot: { baseUrl } })`. A flat target's service image is not in its sysroot envelope either: it ships as its own envelope (`svcimg-<target>.tinyc.js`) in the same place, and is retrieved only when a link actually places it — an async output (`outputFileAsync`, `callMainAsync`) whose program references the service surface fetches it on demand and completes the deployment unit; a program that never references the surface never triggers the fetch. `tinyc.loadServiceImage()` performs the same fetch explicitly.

`tinyc-web.js` is regenerated from the module sources with:

```
npm run build:web     # node build-web-bundle.mjs (esbuild)
```

### Command-line mode

```js
const exitCode = tinyc.callMain(['-o', '/out/a.o', '-c', '/src/main.c']);
```

`callMain` fills `argv[0]` with the virtual binary path (`/sysroot/bin/tinyc`) and calls the exported `tinyc_main` (falling back to `main`). It returns the exit code. The exported main is not reentrant; a nested `callMain` throws.

The argument list is led by the instance defaults — the same defaults `createState` applies to a fresh state, so a hosted program compiles and links the same way through both surfaces: on the wasm32-wasi target, `-nostdlib` (the target is freestanding: its sysroot carries no `crt1.o`/`crti.o`, and products are entered through libtcc1 and the shim layer), and one `-I` per registered include directory (the sysroot's include directory among them, registered from the sysroot manifest at load). A default the caller already named, in joined or separate form, is not repeated. So on wasm32-wasi, `tinyc.callMain(['-o', '/prog.wasm', '/prog.c'])` links a plain hosted program — standard headers, a `main` — with nothing further named.

### Fine-grained API

```js
const state = tinyc.createState();
state.setOutputType(1); // TCC_OUTPUT.MEMORY
state.addIncludePath('/deps/include');
state.compileString('int answer() { return 42; }');
state.delete();
```

State methods mirror the libtcc functions they call (`tcc_compile_string`, `tcc_add_include_path`, `tcc_add_file`, …). A method whose export is missing from the native module throws `TinycMissingExportError` naming that export.

`state.setOptions(str)` takes a compiler-style option string and routes each option to the state surface that carries it: `-I` to `addIncludePath`, `-isystem` to `addSysincludePath`, `-L` to `addLibraryPath`, `-B` to `setLibPath`, `-D`/`-U` to `defineSymbol`/`undefineSymbol`, and `-c`/`-shared` to `setOutputType(TCC_OUTPUT.OBJ / TCC_OUTPUT.DLL)`. Joined (`-I/foo`) and separate (`-I /foo`) forms both work, and the string is split with the native parser's quoting rules (double quotes group a token; `\"` and `\\` are escapes). A `-l<name>` is recorded and added with `addLibrary` when the state forms a product — at `outputFile()` or `relocate()`, including the product a `run()` builds — because a library is pulled for the symbols undefined at the moment it is added; a name that cannot be found fails there, naming the library. `-o`, `-E`, `-r` and input files have no meaning on a state and throw, naming the surface that carries the intent (`outputFile(path)` or `run(..., { outputPath })` for `-o`; `addFile` / `compileFile` / `compileString` for input files). Every other option is forwarded to `tcc_set_options`, where the native parser accepts or rejects it. `run()` replays the recorded options on its internal state without the output-form options — a run always forms its own product. One forwarded option worth naming: for the `wasm32-wasi` target, `-Wl,-stack=<bytes>` (or `-Wl,-z,stack-size=<bytes>`) sets the produced module's C stack size — 1 MiB by default, a positive multiple of 16 up to 1 GiB.

### Virtual filesystem and adding files

There is no real filesystem for TCC to point at in a browser, so user files enter the virtual filesystem by content. This is the browser form of the "dynamically add local files" rule:

```js
await tinyc.addFile('/src/main.c', 'int main() { return 0; }');   // string / Uint8Array / ArrayBuffer
await tinyc.addFile('/src/util.h', fileFromAnInputElement);       // File or Blob
await tinyc.addFileFromUrl('/deps/sqlite3.h', 'https://example.com/sqlite3.h');
tinyc.registerIncludeDir('/deps');                                // -> tcc_add_include_path on new states
```

File contents are persisted in a store (`vfs-store.mjs`), not held in memory: one IndexedDB database per target — `tinyc-web-fs-<target>`, a single `files` table keyed by path — wherever IndexedDB exists (browsers and Web Workers), and an in-memory backend where it does not (Node, tests), or when an IndexedDB open fails. A custom store or store factory can be injected per load (`loadTinyc({ fsStore })` / `loadTinyc({ storeFactory })`). What the virtual FS itself keeps in memory is only the path index (path → size/mtime) plus an LRU content cache (at most 32 files and 16 MiB in total, `VFS_CACHE_MAX_ENTRIES` / `VFS_CACHE_MAX_BYTES`). `loadTinyc` opens the store and loads the index before resolving, so an instance starts with the files an earlier session of the same target left behind — sysroot files among them are recognized and not fetched again. When the native module is an Emscripten build, files are additionally mirrored into the module's `FS` (the compile working set has to live there while TCC runs); that mirroring is confined to `VirtualFS.mountTo`/`syncFile`, the Emscripten FS adaptation point.

The native module's filesystem is WasmFS (build.sh passes `-sWASMFS=1`; `-sFORCE_FILESYSTEM=1` is what includes the JS `FS` API the mirroring goes through), and its root backend is memory. Before mirroring, `loadTinyc` tries to mount the WasmFS OPFS backend — the browser's on-disk origin private file system — at `/opfs` inside the module filesystem, and `tinyc.fsBackend` reports which backing the module filesystem ended up with: `'opfs'` or `'memory'`. The mount runs only inside a Web Worker: OPFS synchronous access handles exist only in workers, and creating the backend spawns its proxy worker thread, a spawn that deadlocks when attempted from the module's host thread. It also needs a module whose threads can wait for the backend's asynchronous operations, so each target ships a second, OPFS-flavor module (build.sh with `OPFS_FLAVOR=1`: pthreads with `PROXY_TO_PTHREAD`, plus a mount entry that runs the mount on a module thread) in the envelope `tcc-<target>-opfs.tinyc.js` next to the plain one. In a worker inside a cross-origin isolated context — which the flavor module's shared memory requires — `loadTinyc` loads the flavor envelope, falling back to the plain envelope when the flavor is absent or fails to start; everywhere else it loads the plain envelope directly. A mount that succeeds is verified by a write/read probe through the JS `FS` API before the instance reports `'opfs'`; any failure — main thread, a browser without OPFS, a rejected mount, a failed probe — silently leaves the memory backend in place. Files are written into the module filesystem through the `FS` fd calls (`open`/`write`/`close`): the `FS.writeFile` of the pinned Emscripten (3.1.64) returns without closing the file on any non-empty write, which on the OPFS backend leaves the file locked by its open sync access handle, while the fd calls close every write, so a mirrored file is left holding exactly its content and fully closed. With `'opfs'`, the mirrored compile working set is rooted at the mount point: a virtual-FS path `P` lives inside the module at `/opfs` + `P`, on disk, and every path handed to the native module is relocated to match — the mirror writes and unlinks, `tcc_add_file`, the include/library/lib path registrations, `tcc_output_file`, and the path arguments in `callMain` argv (argv[0], `-o` values, input files) — with compiled products read back from there into the virtual FS. The virtual FS's own paths never change; only the module-side location moves. With `'memory'`, the working set sits at the virtual-FS paths in the memory-backed root, exactly as the paths read.

The full file lifecycle is available on the instance (and on `tinyc.fs`): write with `addFile` / `addFileSync`, read with `readFile` (bytes) / `readTextFile` (string) — `exportFile` / `exportBlob` read a compiled product's bytes out the same way on the native targets, and refuse a wasm32 product's module forms as described under *Getting compiled products out* — enumerate with `listFiles(prefix)`, and delete with `removeFile(path)` (index entry, persisted record and the mirrored copy inside the native module) or `clearFiles()` (everything except the mounted sysroot under `/sysroot/`).

Two timing rules follow from the store being asynchronous. `addFile` resolves once its content is persisted; `addFileSync` updates the index, cache and native mirror immediately but only queues the store write (the deletes from `removeFile` / `clearFiles` are queued the same way) — `await tinyc.whenIdle()` is the point where everything queued has landed. And synchronous reads are served from the content cache: anything written or read during the session is cached, but a file restored from the store that has not been touched yet is not — reading it with `readFile` / `exportFile` throws and names the async form, `readFileAsync` / `readTextFileAsync` / `exportFileAsync`, which reads it from the store and warms the cache.

`compileFile(path)` compiles a virtual-FS source through `tcc_compile_string` with a `#line` marker carrying the path; `state.addFile(path)` passes the path to `tcc_add_file` for sources, objects and archives.

The add surfaces also accept URLs directly. Fetching is asynchronous in a browser, so the URL forms are async state methods: `state.addIncludePathFromUrl(url)`, `state.addSysincludePathFromUrl(url)` and `state.addLibraryPathFromUrl(url)` register a remote directory — headers and libraries then resolve by name underneath it — and `state.addFileFromUrl(url)` fetches one file (a source, a library, or a zip package, decided by its content bytes) and adds it like a local file. `state.compileStringAsync(source)` and `state.compileFileAsync(path)` fetch everything the compilation needs — the include closure of its sources, and each named library — before compiling, so compilation itself never waits on the network; the synchronous methods throw on a URL argument and name the async form to use. Fetched bytes live under `/url/<sha256 of the URL>/` in the virtual filesystem, which is itself the cache: a resource already materialized there is not fetched again, in this session or a later one. Command-line mode has both forms: `tinyc.callMainAsync(args)` fetches URL arguments in compiler positions first — a URL given to `-I` / `-isystem` / `-L` (separate or joined form) registers as a directory, a bare URL names one file or zip package, and `-l` names are fetched from the registered URL library directories — then runs the synchronous main over the fetched files; `tinyc.callMain(args)` itself does not fetch and throws on a URL argument, naming `callMainAsync`. Arguments after a `-run` source are the program's own and pass through untouched in both forms.

### IO

IO is plain JS functions — this package needs no trampoline layer:

```js
const lines = [];
tinyc.setIO({
  out: (text) => lines.push(text),
  err: (text) => console.error(text),
  in: () => null, // EOF
});
```

Defaults: `out`/`err` are line-buffered writers onto `console.log`/`console.error`, `in` returns EOF. Per-state `state.setIO(...)` reroutes that state's error channel through `tcc_set_error_func`; native stdout routing is per-module and follows the instance IO.

### Web Worker

```js
import { TinycWorker } from 'tinyc-web/worker';

const worker = new TinycWorker({ target: 'x86_64-linux-gnu', sysroot: true });
await worker.compileString('int f() { return 1; }');
const exitCode = await worker.runCli(['-c', '/src/main.c', '-o', '/out/a.o']);
worker.terminate();
```

`TinycWorker` spawns `worker.mjs` as a module worker and returns promises for the data-carrying surface of a direct instance: `compileString`, `compileFile`, `addFile`, `addFileFromUrl`, `registerIncludeDir`, the virtual-FS operations (`hasFile`, `readFile`, `readTextFile`, `removeFile`, `clearFiles`, `listFiles`, `whenIdle`), `exportFile` / `exportBlob` / `exportRunnableJs` (the worker-side instance applies the same module-form refusal), `runCli`, `callMainAsync`, `runWasmFile`, and `createState`. The `target` option selects the per-target module inside the worker (default `wasm32-wasi`); the run guard applies there too, so `runCli(['-run', ...])` rejects for non-wasm32 targets. `baseUrl` and `transport` steer how the worker-side load retrieves the package's asset envelopes, with the same meaning as in `loadTinyc`. Native output inside the worker is forwarded to the main thread and dispatched to the `io` option (the constructor's, or a later `setIO`).

`worker.init()` resolves to the hosted instance's facts — `{ ready, fsBackend, target, canRun, nativeMode }` — and `worker.fsBackend` reports the same value from then on: the backend the worker-side instance actually ended up with, under the same runtime availability rules as a direct `loadTinyc` (the OPFS flavor in a cross-origin isolated worker, the memory backend on any failure). Before `init()` resolves it is `undefined`.

`createState()` returns a `TinycWorkerState` proxy for a state hosted inside the worker. Its methods return promises of the direct state's results — the configuration calls (`setOptions`, `addIncludePath`, `defineSymbol`, `setOutputType`, …), `compileString` / `compileFile`, the URL surfaces, `outputFile`, `relocate`, `getSymbol`, and `run` with data options (`entry`, `callArgs`, `env`, `stdin`, `heapBase`, `outputPath`) — and `delete()` releases the hosted state.

What cannot cross `postMessage` is rejected by name, never silently ignored: the constructor options `fsStore`, `storeFactory` and `loadModule` (the worker-side instance selects its store and loads the envelopes itself, with the same defaults as `loadTinyc`), a `sysroot.fetchImpl`, a custom `io.in` (guest stdin reads happen synchronously inside the worker and cannot round-trip; stdin there reads as EOF, and run calls take a `stdin` byte option instead), any unknown option key, and per-call options carrying functions — a `fetchImpl` on the URL surfaces, `io` / `shims` / `imports` on run calls, and `mode: 'subprocess'` on a hosted state's `run` (the run already executes inside a worker). The dylink process machinery has no worker form: a process is a live object graph — shared memory and function table, thread workers, callback transports — not request/response data.

Shim functions cannot be registered on a `TinycWorker` from the main thread — a JS function cannot cross `postMessage`, and `worker.registerShim(...)` / `worker.registerShims(...)` throw saying so. The worker-side route is the constructor's `shimModules` option: an array of module URLs. The worker imports each module and registers its default export — a shim map object (`{ name: fn }`) — on its instance:

```js
const worker = new TinycWorker({ shimModules: ['./my-shims.mjs'] });
// my-shims.mjs:  export default { host_log: (ctx, ptr) => { ... } };
```

## SIMD intrinsics

The targets share one freestanding include set, with two
exceptions. The `wasm32-wasi` sysroot additionally carries the
headers that serve the wasm target alone: the SIMD
compatibility headers — `#include <wasm_simd128.h>`, the
WebAssembly SIMD128 intrinsic set, plus wasm forms of
`arm_neon.h`, `xmmintrin.h` and `emmintrin.h`, subsets of the
NEON and SSE/SSE2 surfaces mapped onto v128 operations — and
`dlfcn.h` and `pthread.h`, whose implementations are the wasm
process loader and scheduler; the other targets' sysroots do
not carry those two headers. And the `x86_64-windows` sysroot
omits `math.h`, `tgmath.h` and `tcclib.h`, as described under
*Targets and modules* above. See the root README's "SIMD
intrinsics" section for the per-header breakdown.

## Tests

```
npm test          # node --test test.mjs
npm run test:web  # node --test test-web-bundle.mjs
```

The suite runs the glue logic in Node against a mock module implementing the `tcc_*` names, supplied through the package's internal test seam: virtual FS intake from string, `Blob`/`File` and URL sources, include-dir registration reaching `tcc_add_include_path`, IO routing at the Emscripten wiring point and through the error callback, `callMain` argv assembly, the missing-export error, the target registry (two targets coexisting with isolated virtual filesystems, per-target lazy loading), the run guard on non-wasm32 targets and the wasm32 run path, product export, and the per-target sysroot manifests. The run paths are additionally tested with real hand-assembled wasm modules (byte arrays in `test.mjs`, each with its WAT described): a function-style `add` export, a `_start` module writing through the WASI `fd_write` shim and exiting via `proc_exit`, the WASI argv shim, the default libc shims (`printf` formatting into IO, `memcpy`, `malloc`/`free` heap reuse, `options.imports` overriding a default shim), and the custom-shim surface — the missing-import diagnostic with its exact list, instance-level registration with `ctx.readCString`, per-run override of an instance registration, `unregisterShim`, `callMain -run` shim forwarding, package-global registration, and the `TinycWorker` boundary errors — the shim registration boundary, the constructor's named rejection of unpostable and unknown options, and the worker protocol itself (fsBackend readback, the virtual-FS / export calls and the state handle protocol) against a scripted fake Worker. The second suite (`test-web-bundle.mjs`) rebuilds `tinyc-web.js`, loads it as a classic script in a Node `vm` context dressed up as a browser page (fake `document.currentScript` and `location`), and checks the `TinycWeb` global against the module build's export list, the script-scenario base-URL rules (script directory, page-directory fallback, `baseUrl` override), the inlined per-target sysroot manifests, and the mock-module and hand-written-wasm run paths inside the bundle.
