# tinyc for Pyodide

**English** | [简体中文](README.zh-CN.md)

TinyC (TCC) as an embedded compiler for Pyodide. The package
bundles the tinyc-web JavaScript build and one compiler envelope
per target, and loads all of it by itself: `import tinyc_web` is
the whole setup — no host-page preload, no JavaScript glue in
user code. The sysroot envelopes are not bundled (since the
on-demand packaging change): each target's sysroot envelope is a
separate file of the matching GitHub Release, fetched per target
on first use from the sysroot base URL the deployment configures
with the `TINYC_COMPONENT_BASE_URL` environment variable. A flat
target's service image is not in its sysroot envelope either: it
is its own envelope (`svcimg-<target>.tinyc.js`), registered
alongside the sysroot's and fetched only when a link actually
places it — a program that never references the service surface
never triggers the fetch.

The API mirrors the native `tinyc` package (`State`, `run_cli`,
`run_cli_capture`, `IO`, `TinyCError`, the `TCC_OUTPUT_*`
constants). The compiler underneath is the JavaScript
`TinycState` from tinyc-web, held through Pyodide proxies.

`export_runnable_js(path)` exports a compiled wasm32 product
from the instance's virtual FS as a single JS product file
(the browser package's `Tinyc.exportRunnableJs` form) and
returns its text. A main product leaves as a runnable JS
bundle: it carries its own runtime — the toolchain units of
its own closure embedded in it — and declares the user's
side modules in its needed list; it never embeds them. A
side module (a `-shared` library) leaves as a complete side
module file, the same form with the library identity: its
own runtime and unit in one file, registered with that
identity, to be placed beside the main product that loads
it by name — through the product's needed list, or through
the `dlopen` call no list records. A product linked
`-rdynamic` carries the dual identity and both runs and
loads as a library. Unit bytes never cross the API, here
either.

The same rule shapes what `State.output_file` and the
`run_cli` output path write back to the Python filesystem:
a wasm32 main product is written as its runnable JS bundle,
a side module as its complete side module file, and any
other output as its bytes.

## Install

Build a wheel from this directory and install it into the
Pyodide environment (for example with `micropip`):

```
python -m pip wheel . -w dist
```

## Quick start

```python
import tinyc_web

with tinyc_web.State() as s:
    s.compile_string("int add(int a, int b) { return a + b; }")
    add = s.function("add")
    assert add(19, 23) == 42

code, out = tinyc_web.run_cli_capture(["--version"])
```

On the page main thread the package runs in its asynchronous
tier: the same calls return awaitables, so `await` them
(`await s.compile_string(...)`, `add = await s.function("add")`,
`await add(19, 23)`). In a worker it runs in its synchronous
tier and the calls above work as written. The tier is chosen
once, at import.

The synchronous tier waits out initialization with Pyodide's
`run_sync`, so the Python entry point that first touches the
package must be a promising one — in JavaScript terms, call it
through `callPromising` (or run a JSPI-enabled Pyodide build).
The asynchronous tier has no such requirement.

## Targets

The default target is `wasm32-wasi`: code compiles to WebAssembly
and runs in place. Other bundled targets cross-compile (for
example to `x86_64-linux-gnu` ELF objects). `$TINYC_TARGET_TRIPLE`
selects the target before import; `tinyc_web.bundled_targets()`
lists what the package carries and `tinyc_web.target_triple()`
reports the active one.

## Files and IO

The compiler works in tinyc-web's virtual file system. Files
named in `compile_file`, as `run_cli` inputs or as the `-o`
product cross between the Python filesystem and the virtual one
automatically: inputs are uploaded when the virtual copy is
missing, products are written back after the call.

`IO` is the same surface as in the native package — `stdio`,
`null`, `buffer`, `file`, `callback` — carrying bytes at the
Python surface. A state's IO receives that state's diagnostics
and the output of programs it runs; `run_cli`'s IO additionally
receives the compiler's own output (`--version`, `-E`, …).
Differences from the native package:

- `IO.fd(...)` has no counterpart here and raises `TinyCError`.
- `State.function(...)` carries numeric arguments and returns;
  richer signatures go through `State.run` or `run_cli`.
- There are no host binaries, so `host_triple`, `native_path`,
  `dist_dir` and `resolve_native` do not exist here;
  `assets_dir()` points at the bundled files instead.

## Package layout

```
tinyc_web/
├─ __init__.py       the API surface
├─ _bootstrap.py     tier detection and the self-loading init
└─ assets/           the tinyc-web JS build, the compiler
                     envelopes and the sysroots, per target
bundle_assets.py     rebuilds assets/ from ../browser
tests/               the shared case list and its two runners
```

`bundle_assets.py` regenerates `assets/` from the sibling
tinyc-web package's current build (its JavaScript sources are
bundled fresh; the compiler and sysroot envelopes are taken from
its asset files). Targets whose compiler module is not built in
`../browser` are skipped.

Regenerating the committed assets for all nine targets takes the
repository's full build first, because each target's sysroot
envelope carries that target's `libtcc1.a`:

```
./build.sh                        # repo root: build/dist/<triple> for all 9 targets
cd packages/browser
for t in wasm32-wasi x86_64-linux-gnu aarch64-linux-gnu \
         riscv64-linux-gnu x86_64-windows aarch64-linux-android \
         x86_64-linux-android arm64-apple-darwin x86_64-apple-darwin; do
  TARGET=$t ./build.sh            # needs an activated Emscripten SDK (3.1.64)
done
cd ../pyodide
python3 bundle_assets.py          # rewrites tinyc_web/assets/, asserts nothing
python3 -c "import json; print(len(json.load(open('tinyc_web/assets/targets.json'))['targets']))"
                                  # prints 9 when every target bundled
```

`bundle_assets.py` resolves each target's `libtcc1.a` the same
way `../browser/build-sysroot-envelopes.mjs` does: the wasm32
browser build's own `build/wasm32-src/libtcc1.a` for
`wasm32-wasi`, then `build/dist/<triple>/lib/tcc/libtcc1.a`
(the Windows target's sits under `lib/tcc/win32/lib/`), then the
Python package's staged sysroot, then the wasm-backend install
tree. Verify the result with the Node harness, which consumes
the committed assets exactly as committed:

```
cd tests && npm ci && node run_node.mjs   # NODE SYNC TIER: PASS, 15/15
```

## Tests

`tests/cases.py` is one case list run by both tiers:

```
cd tests && npm install        # provides pyodide
node run_node.mjs               # synchronous tier, Node worker
node run_page.mjs               # asynchronous tier, Chromium page
```
