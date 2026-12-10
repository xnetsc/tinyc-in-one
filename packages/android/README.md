# TinyC Android package (AAR)

**English** | [简体中文](README.zh-CN.md)

Bring the TCC compiler into an Android app as an AAR: the app calls
`com.tinyc.Tinyc` in-process to compile C code, and can also run it
with command-line semantics in one call (`Tinyc.runCli`). On the
native side is the Android variant of the dual-form file,
`libtinyc.so` (the libtcc kernel + a JNI entry), with target triples
mapped to ABIs: arm64-v8a → `aarch64-linux-android`, x86_64 →
`x86_64-linux-android`. Host and target are both Android; the
sysroot uses bionic's headers and libraries.

## Integration

Gradle (app module):

```gradle
dependencies {
    implementation files('libs/tinyc-android-release.aar')
}
```

The AAR carries only the arm64-v8a and x86_64 ABIs; the app's minSdk
must be at least 24.

Initialization (call once, in Application or at the first point of
use):

```java
TinycAssets.Paths paths = TinycAssets.init(context);
```

`init` does two things: it extracts the toolchain and sysroot for
the current ABI's triple from assets into
`filesDir/tinyc/<version>/<triple>/` (assets are not real files and
TCC cannot read them, so they must land on disk first; an existing
extraction is reused via its marker), and it records the real path
of `libtinyc.so` so `runCli` can fill `argv[0]`.

The AAR carries only the device ABI's own target: its toolchain
and sysroot in assets, and its `libtinyc-<target>.so` in jniLibs.
Every other target is a pair of downloadable components — a
compiler component (the target's `.so`) and a sysroot component —
listed with sha256 hashes in the `packaging-manifest.json` the
AAR carries in assets. `TinycAssets.init(context, target)` for a
cross target downloads the two components automatically on first
use, verifies them against the manifest, unpacks them into
`filesDir/tinyc-components/`, and maps the sysroot into the same
toolchain/sysroot shape the bundled target uses. A flat target's
service image is a separate component of its own, not part of
the sysroot component: it is downloaded only when a compiled
program actually references the service surface, at the moment
the link places it next to the output to form the deployment
unit. The canonical
source of the components is the matching GitHub Release's assets;
a deployment can point the library at a mirror with the
`TINYC_COMPONENT_BASE_URL` setting (on Android, the system
property `tinyc.component.base.url`).

## Usage

Session-style API (corresponding one-to-one to libtcc's `tcc_*`):

```java
try (Tinyc t = Tinyc.create(paths)) {
    t.setOutputType(Tinyc.OUTPUT_OBJ);
    t.addIncludePath("/data/user/0/com.example/files/mylib/include");
    t.compileString("int answer(void) { return 42; }");
    t.outputFile(new File(dir, "answer.o").getAbsolutePath());
}
```

Command-line semantics (corresponding to the dual-form file's
`tinyc_main` entry; returns the exit code, serialized process-wide):

```java
int rc = Tinyc.runCli("-o", outPath, "-I", includeDir, sourcePath);
```

IO (defaults to the real stdio; each channel can be replaced with a
stream or a callback, and callbacks receive raw byte chunks):

```java
TinycIO io = TinycIO.of(byteArrayOutputStream, byteArrayOutputStream, null);
t.setIO(io);              // session style
Tinyc.runCli(io, "-E", sourcePath);   // command-line style
```

Adding headers and libraries dynamically means handing over local
real paths at runtime — no copying, no packaging: directories go
through `addIncludePath` / `addLibraryPath`, a single library file
through `addFile`, and a single header file by adding its parent
directory to `addIncludePath`. Paths point at real files readable
inside the app sandbox. User paths come before the bundled sysroot,
so a user header wins on a name clash: the sysroot paths bound by
`Tinyc.create(paths)` are registered only just before the first
compile action, so user paths added earlier are naturally in front.

Host functions: `addSymbol(name, signature, fn)` registers a Java
method the compiled code can call by name (`tcc_add_symbol`).
The signature is `<ret>(<params>)` with type letters i (int),
l (long), d (double) and v (void return); at most 3 parameters —
anything outside that surface is rejected with an exception, not
silently misaligned. Arguments arrive boxed (Integer / Long /
Double) in `fn.invoke(...)`, which returns the boxed result. The
JNI layer bridges through a fixed trampoline table: 16 slots
shared by all sessions (`Tinyc.MAX_HOST_SYMBOLS`). Scope: the
registered address lives in this process, so the symbol resolves
only for in-process execution (MEMORY output, via `run(...)`).
File output is not supported: once a host symbol is registered,
`outputFile` throws instead of writing a file with this process's
addresses baked in.

Notes:

- `Tinyc.run(...)` and `-run` inside `runCli` run the compiled code
  inside this process; the target program's exit and crashes belong
  to the host app.
- `Tinyc.runMode(mode, programName, progArgs...)` runs the compiled
  program with an execution mode and returns a `RunStatus` — `kind`
  `"exited"` with `exitCode`, or `"signaled"` with `signal`. Mode
  `"in-process"` is `run`. Mode `"subprocess"` forks after compile
  and relocation: the child jumps to the program entry and the
  parent reports its real termination status while the app process
  stays alive. Neither mode is a security sandbox: the child runs
  with the app's UID and permissions.
- `TinycImage` loads an executable ELF image with the user-mode
  loader (`TinycImage.load(path)` / `loadMemory(bytes, name)`):
  the image is mapped, relocated and bound by the loader itself
  and runs without the system loader and without being executed
  from disk — the form that works under the targetSdk 29+ ban on
  executing written files. Only position-independent images
  (ET_DYN) are supported; dependencies found next to the image
  are loaded recursively, other dependencies come from the
  process running it. `image.run(mode, args...)` runs it with
  the same two modes; `image.symbol(name)` returns an exported
  symbol's address in this process. For images, mode
  `"subprocess"` runs in a separate process: the AAR declares a
  private runner service (`android:process=":tinyc_runner"`,
  same UID and permissions — crash/exit isolation, not a
  sandbox) which loads the same image in its own process and
  runs it, and this process receives the real termination
  status (exit code or signal). The handoff travels as files
  in the app's private directory (the image and a request file
  with the target, the image path and argv); Binder carries
  only the handoff directory path and the packed status. The
  mode needs a Context: call `TinycAssets.init(context)` once
  (it registers the application Context) or
  `TinycRunnerClient.install(context)`; without one the run
  fails with a named error instead of silently running
  in-process. A file-loaded image is loaded from its path at
  run time inside the runner process, so the path must stay
  valid until the run returns; a memory-loaded image's bytes
  are retained by `TinycImage` and handed over through the
  handoff file.
- A single `Tinyc` instance is not thread-safe; do not share one
  across threads. `runCli` is serialized internally.
- IO callbacks execute synchronously on the thread that started the
  compile; an exception thrown by a callback is stored by the JNI
  layer and rethrown as-is on the Java side after the native call
  returns — it never crosses the C stack.

## Package contents

```
src/main/
├─ java/com/tinyc/
│  ├─ Tinyc.java          session-style API + runCli
│  ├─ TinycNative.java    JNI declarations (package-private)
│  ├─ TinycIO.java        IO interface and stream adapters
│  ├─ TinycAssets.java    assets extraction/init (depends on android.*)
│  ├─ TinycComponents.java  cross-target component fetch, verify, cache and sysroot mapping (pure logic)
│  ├─ TinycImage.java     user-mode loader image API
│  ├─ RunStatus.java      run-mode termination status (pure logic)
│  ├─ TinycRunner.java    image runner handoff: bridge registry and request file codec (pure logic)
│  ├─ TinycRunnerClient.java  binds the runner service and hands runs over (depends on android.*)
│  ├─ TinycRunnerService.java the android:process runner component (depends on android.*)
│  ├─ TinycArgs.java      argv assembly (pure logic)
│  └─ TinycException.java
├─ jni/
│  ├─ tinyc_jni.c         JNI glue: forwards tcc_* / tinyc_main, IO callback and host-symbol trampolines
│  ├─ tinyc_kernel_adapter.c  kernel adapter layer, compiled into libtinyc.so together with the JNI glue
│  ├─ tinyc_kernel.h      the kernel's added declarations (TCCIO, tinyc_main)
│  ├─ CMakeLists.txt      used when the kernel build compiles the JNI glue into libtinyc.so
│  └─ Android.mk          the ndk-build version of the same
├─ jniLibs/<abi>/         the ABI's own-target libtinyc-<target>.so (arm64-v8a, x86_64), placed there by the native-libs build
└─ assets/
   ├─ packaging-manifest.json  the component index (components section only)
   ├─ toolchain/<triple>/   the two android targets only: TCC's own headers, libtcc1.a and runmain.o
   └─ sysroot/<triple>/     the two android targets only: the bionic system headers and libraries (include/, lib/)
```

## SIMD intrinsics

The bundled headers include SIMD intrinsic headers for both
Android targets, in the sysroot's `lib/tcc/include/` — the
compiler's default include path, so there is nothing extra to
install and no `-I` to add:

- `aarch64-linux-android`: `#include <arm_neon.h>` — the ACLE
  NEON surface; the dot-product family needs
  `-march=armv8.2-a+dotprod` or a later baseline.
- `x86_64-linux-android`: `#include <immintrin.h>` — SSE
  through the AVX-512 subsets, gated by `-march` (`x86-64-v3`
  for AVX2 level, `x86-64-v4` for AVX-512).

The root README's "SIMD intrinsics" section lists, per header,
which instructions are covered and which extensions are not
provided.

## Building

The `libtinyc.so` in `jniLibs` and the actual contents of
`assets/toolchain` are build products: the source tree carries only
the directory layout, and the `native-libs` mode generates them
with the NDK (the kernel unity build + the JNI glue, one .so per
ABI; it also stages TCC's own headers, libtcc1.a and runmain.o into
the toolchain assets; when the toolchain assets change from
placeholders to real content, it increments
`TinycAssets.ASSETS_VERSION`, and devices discard the old extraction
directory accordingly). Run it once before assembling the AAR:

```sh
./build.sh native-libs   # requires an NDK (NDK_HOME / ANDROID_NDK_HOME)
./build.sh               # = gradle assembleRelease, product in build/outputs/aar/
```

Gradle build configuration: JDK 17, Android SDK platform 35, AGP
8.6.1.

Auxiliary checks (no device needed):

```sh
./build.sh jvm-test   # compiles all Java sources against android.jar, runs the JVM pure-logic
                      # tests, generates JNI headers with javac -h and checks them against the glue,
                      # and with an NDK does one JNI-glue compile check per ABI (arm64-v8a and x86_64);
                      # output is archived to test-output.txt
./build.sh manual-aar # assembles an .aar from javac + aapt2 + zip in the AAR layout,
                      # at the same output path as the Gradle build
```

Device-side tests live in `src/androidTest/`
(`connectedAndroidTest`) and need a real device or an emulator;
`consumer-test/` is a standalone consumer app module whose device
tests integrate the AAR the way a final user would and call the
public API.
