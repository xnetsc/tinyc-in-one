# Clang side-module fixtures

Prebuilt wasm side modules in the standard clang/wasm-ld form
(the `dylink.0` model), loaded by the test-wasm-libs suite to
cover the loader's second input form next to the project's own
`.tinyc.js` units. The `.wasm` files are committed so the suite
needs no clang toolchain; the C sources they were built from
live in `src/`.

## Toolchain

- wasi-sdk 25.0 (clang 19.1.5), `~/workspace/envs/wasi-sdk-25`.
- A PIC build of wasi-libc, installed as a sysroot at
  `~/workspace/envs/wasi-sysroot-pic`. The sysroot bundled with
  wasi-sdk cannot be used: its `libc.a` is compiled without
  `-fPIC`, and wasm-ld refuses non-PIC objects in a `-shared`
  link. The PIC sysroot is wasi-libc (upstream HEAD at build
  time) configured with the wasi-sdk toolchain file and
  `-DCMAKE_C_FLAGS=-fPIC -DBUILD_SHARED=OFF`, installed with
  `cmake --install`. Fixtures are compiled against this
  sysroot so the libc linked into them is the PIC build.

## Rebuild commands

```sh
CLANG=$HOME/workspace/envs/wasi-sdk-25/bin/clang
PICSYSROOT=$HOME/workspace/envs/wasi-sysroot-pic
cd packages/browser/test-wasm-libs/fixtures/clang

$CLANG --target=wasm32-wasip1 -shared -fPIC -O1 \
  --sysroot=$PICSYSROOT -o libclangcalc.wasm src/libclangcalc.c
$CLANG --target=wasm32-wasip1 -shared -fPIC -O1 \
  --sysroot=$PICSYSROOT -o libclangwasi.wasm src/libclangwasi.c
$CLANG --target=wasm32-wasip1 -shared -fPIC -O1 \
  --sysroot=$PICSYSROOT -o libclangbad.wasm src/libclangbad.c
$CLANG --target=wasm32-wasip1 -shared -fPIC -O1 -nostdlib \
  -Wl,--no-entry -o libclangprov.wasm src/libclangprov.c
$CLANG --target=wasm32-wasip1 -shared -fPIC -O1 -nostdlib \
  -Wl,--no-entry -o libclangcons.wasm src/libclangcons.c libclangprov.wasm
```

`libclangcons.wasm` records `libclangprov.wasm` in its
dylink.0 NEEDED list (the name as given on its link line).
