// tinyc-web: TinyC (TCC) WebAssembly glue layer.
//
// A TCC build has exactly one code generation target, so the native
// side is one WASM module per target (see build.sh), shipped as one
// asset envelope file tcc-<target>.tinyc.js (the Emscripten glue
// source plus the module bytes as base64; see the transport section
// below). loadTinyc() picks the
// module for the requested target from a registry and loads it
// lazily; instances of different targets coexist. This file provides,
// in plain JS:
//   - loadTinyc()          instantiate the WASM module
//   - instance.callMain()  command-line mode through the exported main
//   - TinycState           fine-grained libtcc API (tcc_* exports)
//   - runWasmModule()      execute a compiled wasm32 product: a WASM
//                          module cannot instantiate another module
//                          from inside itself, so running is the
//                          host's (this glue layer's) job — it takes
//                          the product bytes, instantiates them with
//                          the WebAssembly API plus a minimal WASI
//                          shim, and calls _start or a named export.
//                          Products also get default JS libc shims
//                          (runtime-shims.mjs, module "env"); users
//                          can register their own shims at package,
//                          instance and per-run level, and imports
//                          no layer satisfies are reported by name
//                          (TinycMissingImportError) up front
//   - VirtualFS            in-page filesystem; user files enter from
//                          content strings, File/Blob objects or URLs
//   - IO                   JS callbacks directly, no trampoline needed:
//                          this package's host language is JavaScript.
//
// Native module resolution in loadTinyc(), per target: the compiler
// module comes from the per-target asset envelope
// tcc-<target>.tinyc.js built by build.sh, retrieved through the
// §14 transport (fetch reads it as text, script injects it).
// options.loadModule may replace the retrieval step: an async
// loader called with (target, files) that returns that envelope's
// content — its text or its bytes; the package parses the envelope
// and builds the module from it. The built module is cached per
// target.

import manifestWasm32Wasi from './sysroot-manifests/wasm32-wasi.json' with { type: 'json' };
import manifestX86_64LinuxGnu from './sysroot-manifests/x86_64-linux-gnu.json' with { type: 'json' };
import manifestAarch64LinuxGnu from './sysroot-manifests/aarch64-linux-gnu.json' with { type: 'json' };
import manifestRiscv64LinuxGnu from './sysroot-manifests/riscv64-linux-gnu.json' with { type: 'json' };
import manifestX86_64Windows from './sysroot-manifests/x86_64-windows.json' with { type: 'json' };
import manifestAarch64LinuxAndroid from './sysroot-manifests/aarch64-linux-android.json' with { type: 'json' };
import manifestX86_64LinuxAndroid from './sysroot-manifests/x86_64-linux-android.json' with { type: 'json' };
import manifestArm64AppleDarwin from './sysroot-manifests/arm64-apple-darwin.json' with { type: 'json' };
import manifestX86_64AppleDarwin from './sysroot-manifests/x86_64-apple-darwin.json' with { type: 'json' };
import { createDefaultShims, ShimExit } from './runtime-shims.mjs';
import {
  Scheduler, ThreadRecord, createSimPthreadShims, ThreadExitSignal,
  HDR_TID_COUNTER, createCoordinatorPthreadShims,
} from './threads.mjs';
import { MemoryFsStore, openFsStore } from './vfs-store.mjs';

export { MemoryFsStore, IndexedDbFsStore, createFsStore } from './vfs-store.mjs';

// Helpers the thread-worker runtime (threads.mjs, entered from
// worker.mjs) builds replicas with. Not part of the public
// embedding surface.
export {
  manifestToLibrary, libraryFromBytes, parseImportTypes,
  makeWrapperFunction, createWasiShim, createShimContext,
  canonicalModulePath, evaluateJsModule,
};

// Helpers the runnable JS product runtime (product-entry.mjs,
// bundled by build-product-runtime.mjs) builds on. Not part of
// the public embedding surface.
export {
  manifestEnvelopeText, simdVariantFile, base64ToBytes,
  parseManifestEnvelopes,
};

// The module-form execution machinery: entry points that take
// a compiled module's bytes and run them. The package's own run
// paths (TinycState.run, Tinyc.callMain, Tinyc.runWasmFile, the
// product runtime, the worker endpoint) and the package's test
// suites build on these; embedders run products through the
// Tinyc instance and state surface instead, and take products
// out as runnable JS bundles (Tinyc.exportRunnableJs). Not part
// of the public embedding surface.
export {
  runWasmModule, runWasmModuleSync, runStandaloneProduct,
  libtcc1ExportsFromUnit, executeProductBytes,
  writeModuleData, readModuleData, readModuleCString,
  createProcess,
};

/** The default target's sysroot manifest (sysroot-manifests/wasm32-wasi.json). */
export const sysrootManifest = manifestWasm32Wasi;

// Every target's sysroot manifest, statically imported so the data is
// part of the module graph: the classic-script bundle (tinyc-web.js)
// inlines all of them, and loadSysrootManifest never fetches JSON at
// runtime.
const SYSROOT_MANIFESTS = Object.freeze({
  'wasm32-wasi': manifestWasm32Wasi,
  'x86_64-linux-gnu': manifestX86_64LinuxGnu,
  'aarch64-linux-gnu': manifestAarch64LinuxGnu,
  'riscv64-linux-gnu': manifestRiscv64LinuxGnu,
  'x86_64-windows': manifestX86_64Windows,
  'aarch64-linux-android': manifestAarch64LinuxAndroid,
  'x86_64-linux-android': manifestX86_64LinuxAndroid,
  'arm64-apple-darwin': manifestArm64AppleDarwin,
  'x86_64-apple-darwin': manifestX86_64AppleDarwin,
});

// ---------------------------------------------------------------------
// Asset base URL
//
// The per-target envelope files and the sysroot files resolve
// against a base captured for the environment this code runs in:
//   - ES module: this module's own URL (import.meta.url), so assets
//     sitting next to index.mjs are found;
//   - classic-script bundle (tinyc-web.js): the directory of the
//     <script> element that loaded the bundle, captured below from
//     document.currentScript while the bundle executes, so assets
//     sitting next to tinyc-web.js are found; when no script URL is
//     available, the page's own directory (location.href) is used.
// loadTinyc's baseUrl option overrides the base per call.
// ---------------------------------------------------------------------

const SCRIPT_DIR_HREF = (() => {
  try {
    const script = typeof document !== 'undefined' ? document.currentScript : null;
    if (script && script.src) return new URL('.', script.src).href;
  } catch { /* no usable script URL */ }
  return null;
})();

const MODULE_URL = (() => {
  try {
    return import.meta.url || null;
  } catch {
    return null;
  }
})();

const PAGE_DIR_HREF = (() => {
  try {
    if (typeof location !== 'undefined' && location.href) {
      return new URL('.', location.href).href;
    }
  } catch { /* no page URL */ }
  return null;
})();

/** baseUrl values are directory URLs: a missing trailing slash is
 *  added, so "https://host/libs" names the directory, not a file. */
function dirHref(url) {
  return url.endsWith('/') ? url : url + '/';
}

/** Absolute URL of an asset file: resolved against baseUrl when
 *  given, else against the captured environment base. */
function assetUrl(name, baseUrl) {
  const base = baseUrl
    ? dirHref(baseUrl)
    : SCRIPT_DIR_HREF ?? MODULE_URL ?? PAGE_DIR_HREF;
  return base ? new URL(name, base).href : name;
}

/** Virtual path placed in argv[0] when calling the exported main. TCC
 *  derives its library path from argv[0]; the sysroot is mounted at
 *  /sysroot in the virtual filesystem, so argv[0] points inside it. */
export const VIRTUAL_BIN_PATH = sysrootManifest.binPath;

export class TinycError extends Error {
  constructor(message, code) {
    super(message);
    this.name = 'TinycError';
    if (code !== undefined) this.code = code;
  }
}

/** Thrown when a required tcc_* / main export is not present in the
 *  loaded native module. The message always names the missing export. */
export class TinycMissingExportError extends TinycError {
  constructor(exportName) {
    super(
      `tinyc: native module does not export "${exportName}". ` +
      `The WASM build must list it in EXPORTED_FUNCTIONS (see build.sh).`
    );
    this.name = 'TinycMissingExportError';
    this.exportName = exportName;
  }
}

// ---------------------------------------------------------------------
// Targets
//
// A TCC binary has exactly one code generation target, fixed when it
// is built; upstream ships parallel cross-compiler variants instead
// of one multi-target binary. This package does the same: one WASM
// module per target, shipped as one asset envelope file
// tcc-<target>.tinyc.js, chosen through the registry below and
// loaded lazily — only the requested target's module is ever
// fetched. Instances of different
// targets coexist in one page; each has its own virtual FS and its
// own sysroot manifest (sysroot-manifests/<target>.json).
//
// Compiling and running are different things here. The compiler's
// host platform in a browser is WebAssembly itself, so only the
// wasm32 target's output can run in the browser (the produced module
// is instantiated and executed). Every other target compiles to
// files only; the glue layer rejects run requests for them up front
// (TinycRunNotSupportedError) instead of passing them to the native
// module to fail there.
// ---------------------------------------------------------------------

export const DEFAULT_TARGET = 'wasm32-wasi';

export const TARGETS = Object.freeze({
  'wasm32-wasi': { runnable: true, description: 'WebAssembly (WASI); output runs in the browser' },
  'x86_64-linux-gnu': { runnable: false, description: 'Linux x86-64 ELF' },
  'aarch64-linux-gnu': { runnable: false, description: 'Linux AArch64 ELF' },
  'riscv64-linux-gnu': { runnable: false, description: 'Linux RISC-V 64 ELF' },
  'x86_64-windows': { runnable: false, description: 'Windows x86-64 PE' },
  'aarch64-linux-android': { runnable: false, description: 'Android AArch64 ELF (bionic)' },
  'x86_64-linux-android': { runnable: false, description: 'Android x86-64 ELF (bionic)' },
  'arm64-apple-darwin': { runnable: false, description: 'macOS arm64 Mach-O' },
  'x86_64-apple-darwin': { runnable: false, description: 'macOS x86-64 Mach-O' },
});

export const SUPPORTED_TARGETS = Object.freeze(Object.keys(TARGETS));

export function isRunnableTarget(target) {
  return Boolean(TARGETS[target]?.runnable);
}

export function targetModuleFiles(target) {
  return { envelopeFile: `tcc-${target}.tinyc.js` };
}

function assertKnownTarget(target) {
  if (!Object.hasOwn(TARGETS, target)) {
    throw new TinycError(
      `tinyc: unknown target "${target}". Supported targets: ${SUPPORTED_TARGETS.join(', ')}`
    );
  }
}

/** Thrown by the glue layer — before anything reaches the native
 *  module — when code tries to run the output of a target that
 *  cannot execute in the browser. */
export class TinycRunNotSupportedError extends TinycError {
  constructor(target) {
    super(
      `tinyc: target "${target}" cannot be run in the browser: in the browser it ` +
      `can only be compiled to a file. Running compiled output is only possible ` +
      `for the "${DEFAULT_TARGET}" target, whose output is WebAssembly and is ` +
      `instantiated and executed by the browser itself.`
    );
    this.name = 'TinycRunNotSupportedError';
    this.target = target;
  }
}

// ---------------------------------------------------------------------
// IO
//
// An IO object is { out, err, in }:
//   out(text) / err(text)  receive decoded text chunks written by TCC
//   in()                   returns the next stdin chunk (string) or
//                          null at EOF; may also return a Promise
// Defaults: out/err are line-buffered writers onto console.log /
// console.error, in returns null (immediate EOF). No fd juggling and
// no host stdio is ever touched: this is the TCCIO interface of the
// native core with JS functions plugged straight in.
// ---------------------------------------------------------------------

function lineBuffered(sink) {
  let pending = '';
  const write = (text) => {
    pending += text;
    let idx;
    while ((idx = pending.indexOf('\n')) >= 0) {
      sink(pending.slice(0, idx));
      pending = pending.slice(idx + 1);
    }
  };
  write.flush = () => {
    if (pending.length > 0) {
      sink(pending);
      pending = '';
    }
  };
  return write;
}

/** The default stdin: immediate EOF. One shared function object,
 *  so an identity comparison can tell "the default stdin" apart
 *  from a caller-supplied one after any number of normalizeIO
 *  spreads (worker.mjs relies on this to name the one io member
 *  a TinycWorker cannot serve). */
const defaultStdin = () => null;

export function createDefaultIO() {
  return {
    out: lineBuffered((line) => console.log(line)),
    err: lineBuffered((line) => console.error(line)),
    in: defaultStdin,
  };
}

export function normalizeIO(partial, base) {
  const io = { ...(base ?? createDefaultIO()) };
  if (partial) {
    for (const key of ['out', 'err', 'in']) {
      if (partial[key] !== undefined) {
        if (typeof partial[key] !== 'function') {
          throw new TinycError(`tinyc: io.${key} must be a function`);
        }
        io[key] = partial[key];
      }
    }
  }
  return io;
}

export function flushIO(io) {
  for (const key of ['out', 'err']) {
    if (typeof io[key]?.flush === 'function') io[key].flush();
  }
}

// ---------------------------------------------------------------------
// Virtual filesystem
//
// File contents are persisted in a store (vfs-store.mjs): one
// IndexedDB database per target where IndexedDB exists, an in-memory
// backend where it does not. What stays in memory here is only the
// path index (path -> { size, mtime }) plus a small LRU content
// cache; the bytes themselves live in the store. Paths are
// POSIX-style and normalized to absolute form ("/src/main.c"). This
// is where the "dynamically add local files" rule of the native
// packages lands in a browser, where there is no real filesystem to
// point TCC at: a local file enters as its content, as a File/Blob
// from an <input> or drag-and-drop, or fetched from a URL.
//
// Synchronous reads (readFile / readTextFile) are served from the
// content cache — everything written or read during this session is
// cached — and throw for a persisted file that is not cached,
// naming readFileAsync / readTextFileAsync as the alternative.
// addFile awaits its store write; addFileSync stays synchronous and
// queues the write instead — await whenIdle() (on the FS or the
// instance) to know queued writes and deletes have landed.
//
// === Emscripten FS adaptation point ===
// When the native module is an Emscripten build, mountTo() copies
// every virtual file into the module's FS (FS.mkdirTree + FS.writeFile)
// and syncFile() keeps single files in sync after each write. The
// compile working set has to live in that FS while TCC runs, so it
// is mirrored there in full — under the bridge's moduleFsPrefix
// ("/opfs", the WasmFS OPFS backend loadTinyc mounts before
// mirroring, when that mount succeeds; the module FS root
// otherwise). Emscripten-FS knowledge in this package is confined
// to those two methods, to removeFile's unlink, and to the OPFS
// mount attempt itself (tryMountOpfsBackend).
// ---------------------------------------------------------------------

/** Content cache bounds for the virtual FS: at most this many
 *  files, and at most this many bytes in total, are held in memory
 *  for synchronous reads. A single file larger than the byte bound
 *  is still cached (the bound is soft for one entry). */
export const VFS_CACHE_MAX_ENTRIES = 32;
export const VFS_CACHE_MAX_BYTES = 16 * 1024 * 1024;

const textEncoder = new TextEncoder();
const textDecoder = new TextDecoder();

export function normalizeVfsPath(path) {
  if (typeof path !== 'string' || path.length === 0) {
    throw new TinycError('tinyc: vfs path must be a non-empty string');
  }
  const parts = [];
  for (const seg of path.split('/')) {
    if (seg === '' || seg === '.') continue;
    if (seg === '..') parts.pop();
    else parts.push(seg);
  }
  return '/' + parts.join('/');
}

/** Whether an error out of the native module's Emscripten FS
 *  layer means "the path is not there": an ErrnoError whose errno
 *  is 44, ENOENT in Emscripten's numbering (not the host's). The
 *  class differs per FS object, so the name is the reliable
 *  identifier — the test the Emscripten source itself prescribes.
 *  Every other failure (a different errno, an abort raised
 *  through the call, a broken FS object) is a failure of the
 *  operation itself, never a missing file. */
function isModuleFsNotPresent(err) {
  return !!err && err.name === 'ErrnoError' && err.errno === 44;
}

/** One-line cause for an Emscripten FS failure, for error
 *  messages: the bare errno for an ErrnoError (a release build's
 *  message is just "FS error"), the message otherwise. */
function describeModuleFsError(err) {
  if (err && err.name === 'ErrnoError') {
    return `ErrnoError ${err.errno}${err.code ? ` (${err.code})` : ''}`;
  }
  return err && err.message ? err.message : String(err);
}

/** Bytes for the content kinds whose bytes are at hand synchronously
 *  (string, Uint8Array, ArrayBuffer); null for Blob/File content,
 *  whose bytes only an asynchronous read can produce. Any other
 *  content is rejected with the addFile content error. */
function contentToBytesSync(content) {
  if (typeof content === 'string') return textEncoder.encode(content);
  if (content instanceof Uint8Array) return new Uint8Array(content);
  if (content instanceof ArrayBuffer) return new Uint8Array(content);
  if (typeof Blob !== 'undefined' && content instanceof Blob) return null;
  throw new TinycError(
    'tinyc: addFile content must be a string, Uint8Array, ArrayBuffer, File or Blob'
  );
}

async function contentToBytes(content) {
  const syncBytes = contentToBytesSync(content);
  if (syncBytes) return syncBytes;
  // File is a Blob subclass; both are read the same way.
  return new Uint8Array(await content.arrayBuffer());
}

export class VirtualFS {
  /** `store` is an opened FsStore (see vfs-store.mjs); its persisted
   *  index becomes this filesystem's initial file set. With no store
   *  argument, a volatile in-memory store is used. loadTinyc opens
   *  the per-target store (IndexedDB by default) before building
   *  the instance's VirtualFS. */
  constructor(store = null) {
    this._store = store ?? new MemoryFsStore();
    this.index = new Map(this._store.index ?? []);
    this.includeDirs = [];
    this._emscriptenFS = null;
    this._moduleFsPrefix = '';
    this._cache = new Map();
    this._cacheBytes = 0;
    this._pending = new Set();
    this._idleError = null;
  }

  /** The kind of the backing store: 'indexeddb' or 'memory'. */
  get storeKind() {
    return this._store.kind;
  }

  _cacheGet(path) {
    const bytes = this._cache.get(path);
    if (bytes) {
      // Refresh recency: re-insert at the newest end.
      this._cache.delete(path);
      this._cache.set(path, bytes);
    }
    return bytes;
  }

  _cachePut(path, bytes) {
    const prev = this._cache.get(path);
    if (prev) {
      this._cache.delete(path);
      this._cacheBytes -= prev.byteLength;
    }
    this._cache.set(path, bytes);
    this._cacheBytes += bytes.byteLength;
    while (
      this._cache.size > 1 &&
      (this._cache.size > VFS_CACHE_MAX_ENTRIES ||
        this._cacheBytes > VFS_CACHE_MAX_BYTES)
    ) {
      const oldest = this._cache.keys().next().value;
      this._cacheBytes -= this._cache.get(oldest).byteLength;
      this._cache.delete(oldest);
    }
  }

  _cacheDelete(path) {
    const prev = this._cache.get(path);
    if (prev) {
      this._cache.delete(path);
      this._cacheBytes -= prev.byteLength;
    }
  }

  /** Queue a store operation kicked off by a synchronous method
   *  (addFileSync / removeFile / clear). Tracked so whenIdle() can
   *  await the queue; the first failure is remembered and rethrown
   *  by whenIdle() instead of surfacing as an unhandled rejection. */
  _queueStoreOp(op) {
    let base;
    try {
      base = Promise.resolve(op());
    } catch (err) {
      base = Promise.reject(err);
    }
    const tracked = base.then(
      () => { this._pending.delete(tracked); },
      (err) => {
        this._pending.delete(tracked);
        if (this._idleError == null) this._idleError = err;
      }
    );
    this._pending.add(tracked);
  }

  /** Resolve once every queued store write/delete has landed.
   *  Rethrows the first queued operation's failure, if any. */
  async whenIdle() {
    while (this._pending.size > 0) {
      await Promise.all([...this._pending]);
    }
    if (this._idleError != null) {
      const err = this._idleError;
      this._idleError = null;
      throw err;
    }
  }

  /** Synchronous half of a write: index, content cache and the
   *  Emscripten FS mirror. Returns the normalized path and the
   *  record to persist. */
  _stage(path, bytes) {
    const p = normalizeVfsPath(path);
    const buf = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
    const meta = { size: buf.byteLength, mtime: Date.now() };
    this.index.set(p, meta);
    this._cachePut(p, buf);
    this.syncFile(p);
    return { p, record: { bytes: buf, size: meta.size, mtime: meta.mtime } };
  }

  /** Add or replace a file. `content` may be a string, Uint8Array,
   *  ArrayBuffer, File or Blob. For the content kinds whose bytes
   *  are at hand (string, Uint8Array, ArrayBuffer) the file is
   *  staged — index, content cache and the Emscripten FS mirror —
   *  synchronously, before this call returns its promise, so a
   *  compile or read issued immediately afterwards, without
   *  awaiting, already sees the file; Blob and File content stages
   *  once its bytes have been read. The returned promise resolves
   *  once the content is persisted in the store. */
  async addFile(path, content) {
    const bytes = contentToBytesSync(content) ?? (await contentToBytes(content));
    const { p, record } = this._stage(path, bytes);
    await this._store.put(p, record);
  }

  /** Synchronous write: index, cache and the Emscripten mirror are
   *  updated immediately (so the file can be compiled and read back
   *  synchronously); the store write is queued behind any other
   *  queued operations — await whenIdle() for it to land. */
  addFileSync(path, content) {
    const bytes =
      typeof content === 'string' ? textEncoder.encode(content) : content;
    const { p, record } = this._stage(path, bytes);
    this._queueStoreOp(() => this._store.put(p, record));
    return p;
  }

  /** Fetch a file from a URL into the virtual filesystem.
   *  `fetchImpl` is injectable for tests and non-window contexts. */
  async addFileFromUrl(path, url, { fetchImpl = globalThis.fetch } = {}) {
    if (typeof fetchImpl !== 'function') {
      throw new TinycError('tinyc: addFileFromUrl needs a fetch implementation');
    }
    const res = await fetchImpl(url);
    if (res && res.ok === false) {
      throw new TinycError(`tinyc: fetching ${url} failed with status ${res.status}`);
    }
    const buf = await res.arrayBuffer();
    const bytes = new Uint8Array(buf);
    const { p, record } = this._stage(path, bytes);
    await this._store.put(p, record);
    return p;
  }

  /** Register a directory as a header search directory. Every state
   *  created afterwards gets it via tcc_add_include_path, in
   *  registration order, ahead of the sysroot, and every callMain
   *  invocation gets it as a leading -I argument (see
   *  Tinyc._callMainDefaults). */
  registerIncludeDir(path) {
    const p = normalizeVfsPath(path);
    if (!this.includeDirs.includes(p)) this.includeDirs.push(p);
    return p;
  }

  getIncludeDirs() {
    return [...this.includeDirs];
  }

  hasFile(path) {
    return this.index.has(normalizeVfsPath(path));
  }

  /** Synchronous read, served from the content cache: files written
   *  or read during this session are cached, so this covers the
   *  compile/read-back paths. A persisted file that is not cached
   *  throws, naming the async alternative — use readFileAsync. */
  readFile(path) {
    const p = normalizeVfsPath(path);
    if (!this.index.has(p)) {
      throw new TinycError(`tinyc: no such file in virtual FS: ${path}`);
    }
    const bytes = this._cacheGet(p);
    if (!bytes) {
      throw new TinycError(
        `tinyc: ${p} is persisted in the virtual FS store but is not in ` +
        `the in-memory cache; read it with readFileAsync() instead`
      );
    }
    return bytes;
  }

  readTextFile(path) {
    return textDecoder.decode(this.readFile(path));
  }

  /** Read a file's content from the store, warming the content
   *  cache, so later synchronous reads of the same file succeed. */
  async readFileAsync(path) {
    const p = normalizeVfsPath(path);
    if (!this.index.has(p)) {
      throw new TinycError(`tinyc: no such file in virtual FS: ${path}`);
    }
    const hit = this._cacheGet(p);
    if (hit) return hit;
    const rec = await this._store.get(p);
    if (!rec) {
      throw new TinycError(`tinyc: no such file in virtual FS: ${path}`);
    }
    this._cachePut(p, rec.bytes);
    return rec.bytes;
  }

  async readTextFileAsync(path) {
    return textDecoder.decode(await this.readFileAsync(path));
  }

  /** Delete one file. Every copy goes: the index entry and cached
   *  content, the persisted record (queued — see whenIdle), and,
   *  when an Emscripten FS is mounted, the mirrored file inside the
   *  native module (an unlink is attempted even for a path missing
   *  from the index, e.g. a file the compiler created natively).
   *  Returns true when the index or the native copy existed. */
  removeFile(path) {
    const p = normalizeVfsPath(path);
    const had = this.index.delete(p);
    this._cacheDelete(p);
    this._queueStoreOp(() => this._store.delete(p));
    let unlinked = false;
    const FS = this._emscriptenFS;
    if (FS && typeof FS.unlink === 'function') {
      try { FS.unlink(this._nativePath(p)); unlinked = true; } catch { /* not present natively */ }
    }
    return had || unlinked;
  }

  /** Delete every file tracked by this virtual FS except the
   *  mounted sysroot (paths under /sysroot/), which stays so the
   *  instance can keep compiling. Store records are deleted (queued)
   *  and mirrors in the native module FS are unlinked as well.
   *  Returns the number of files removed. */
  clear() {
    let removed = 0;
    for (const p of [...this.index.keys()]) {
      if (p.startsWith('/sysroot/')) continue;
      if (this.removeFile(p)) removed += 1;
    }
    return removed;
  }

  listFiles(prefix = '/') {
    const p = normalizeVfsPath(prefix);
    return [...this.index.keys()].filter((f) => f.startsWith(p)).sort();
  }

  // === Emscripten FS adaptation point (see header note) ===
  /** Mirror the whole virtual FS into the native module's FS. The
   *  mounted FS is registered synchronously; copying the persisted
   *  files is asynchronous (their bytes may have to come out of the
   *  store), so this returns a promise loadTinyc awaits before the
   *  instance is handed out. Callers that mount an empty or
   *  cache-resident FS can ignore the promise.
   *  `moduleFsPrefix` is the directory inside the module FS the
   *  mirror lands under — the bridge's moduleFsPrefix ("/opfs" when
   *  the WasmFS OPFS backend is mounted there, "" for the memory
   *  root). It is remembered here so syncFile() and removeFile()
   *  hit the same locations; the virtual FS's own paths, index and
   *  store are unaffected by it. */
  async mountTo(emscriptenFS, moduleFsPrefix = '') {
    this._emscriptenFS = emscriptenFS ?? null;
    this._moduleFsPrefix = moduleFsPrefix ?? '';
    if (!this._emscriptenFS) return;
    for (const path of [...this.index.keys()]) {
      let bytes = this._cacheGet(path);
      if (!bytes) {
        const rec = await this._store.get(path);
        if (rec) {
          bytes = rec.bytes;
          this._cachePut(path, bytes);
        }
      }
      if (bytes) this._writeNative(path, bytes);
    }
  }

  /** Mirror one file into the native FS from the content cache.
   *  Files written through this FS are synced as they are written;
   *  a file whose content is neither cached nor already mirrored
   *  cannot be synced synchronously and is left to mountTo. */
  syncFile(path) {
    const FS = this._emscriptenFS;
    if (!FS) return;
    const bytes = this._cacheGet(path);
    if (!bytes) return;
    this._writeNative(path, bytes);
  }

  /** The location of a (normalized) virtual path inside the
   *  native module's filesystem: under the mount prefix when one
   *  was given to mountTo, at the module FS root otherwise. */
  _nativePath(path) {
    return this._moduleFsPrefix ? this._moduleFsPrefix + path : path;
  }

  _writeNative(path, bytes) {
    const FS = this._emscriptenFS;
    const nativePath = this._nativePath(path);
    const dir = nativePath.slice(0, nativePath.lastIndexOf('/')) || '/';
    if (typeof FS.mkdirTree === 'function') FS.mkdirTree(dir);
    // The mirror write is a replace: the native copy must end up
    // holding exactly `bytes`, so an existing native file is
    // unlinked first and the write lands as a fresh file with
    // exactly the mirrored content.
    if (typeof FS.unlink === 'function') {
      try { FS.unlink(nativePath); } catch { /* not present natively */ }
    }
    FS.writeFile(nativePath, bytes);
  }
}

// ---------------------------------------------------------------------
// Native bridge
//
// Normalizes the three native shapes onto one call interface whose
// function names are exactly the libtcc export names (tcc_new,
// tcc_compile_string, ..., plus main / tinyc_main):
//   'emscripten'  module object with ccall (build.sh output)
//   'raw'         WebAssembly.Instance exports with a memory
//   'mock'        plain object of JS functions with the same names;
//                 strings and handles pass through as JS values.
//                 This is the shape the tests' mock modules take;
//                 they reach the bridge through the internal
//                 loadTinycWithNative seam below.
// ---------------------------------------------------------------------

class NativeBridge {
  constructor(native, io) {
    this.native = native;
    this.io = io;
    /** Directory inside the native module's filesystem under which
     *  the virtual FS is mirrored and native-side paths are rooted:
     *  "/opfs" when loadTinyc mounted the WasmFS OPFS backend there,
     *  "" (the module FS root, the memory backend) otherwise. Set by
     *  loadTinyc once the mount attempt has decided; every path that
     *  crosses into the native module — mirrored files, tcc_add_file
     *  and path registrations, callMain argv, product read-back —
     *  goes through modulePath() so the two stay consistent. */
    this.moduleFsPrefix = '';
    if (native && typeof native.ccall === 'function') this.mode = 'emscripten';
    else if (native && native.memory instanceof WebAssembly.Memory) this.mode = 'raw';
    else if (native && typeof native === 'object') this.mode = 'mock';
    else {
      throw new TinycError(
        'tinyc: unsupported native module shape; pass an Emscripten module, ' +
        'WebAssembly exports, or a mock object implementing the tcc_* functions'
      );
    }
  }

  /** Translate a virtual FS path to the path the native module
   *  knows it by: the normalized path under moduleFsPrefix. With no
   *  prefix (memory backend) the argument passes through exactly as
   *  given, so native calls are unchanged in that mode. */
  modulePath(path) {
    if (!this.moduleFsPrefix) return path;
    return this.moduleFsPrefix + normalizeVfsPath(path);
  }

  has(name) {
    const n = this.native;
    switch (this.mode) {
      case 'emscripten':
        return typeof n['_' + name] === 'function' || typeof n[name] === 'function';
      case 'raw':
        return typeof n[name] === 'function' || typeof n['_' + name] === 'function';
      default:
        return typeof n[name] === 'function';
    }
  }

  requireExport(name) {
    if (!this.has(name)) throw new TinycMissingExportError(name);
  }

  _rawFn(name) {
    return this.native[name] ?? this.native['_' + name];
  }

  /** Call a tcc_* style export. argTypes entries: 'number' | 'string'.
   *  In mock mode arguments pass through as JS values untouched. */
  call(name, returnType, argTypes, args) {
    this.requireExport(name);
    if (this.mode === 'mock') return this.native[name](...args);
    if (this.mode === 'emscripten') {
      return this._callEmscripten(name, returnType, argTypes, args);
    }
    return this._callRaw(name, argTypes, args);
  }

  /** ccall copies 'string' arguments onto the module stack. A
   *  string whose size the caller controls — a whole translation
   *  unit handed to tcc_compile_string is the standing case — must
   *  not ride on the stack: past a small threshold its bytes go
   *  through the module heap and the argument crosses as a plain
   *  pointer, which ccall passes through unchanged. Small strings
   *  (paths, symbol names, options) keep the ccall stack path. */
  _callEmscripten(name, returnType, argTypes, args) {
    const heapPtrs = [];
    const types = argTypes.slice();
    const values = args.slice();
    try {
      for (let i = 0; i < values.length; i++) {
        if (types[i] !== 'string' || typeof values[i] !== 'string') continue;
        const bytes = textEncoder.encode(values[i] + '\0');
        if (bytes.length <= 1024) continue;
        const ptr = this._alloc(bytes.length);
        heapPtrs.push(ptr);
        this.native.HEAPU8.set(bytes, ptr);
        types[i] = 'number';
        values[i] = ptr;
      }
      return this.native.ccall(name, returnType, types, values);
    } finally {
      for (const p of heapPtrs) this._free(p);
    }
  }

  _mem() {
    return new Uint8Array(this.native.memory.buffer);
  }

  _alloc(bytes) {
    const malloc = this._rawFn('malloc');
    if (typeof malloc !== 'function') {
      throw new TinycMissingExportError('malloc (needed to pass strings to the raw WASM module)');
    }
    const ptr = malloc(bytes);
    if (!ptr) throw new TinycError('tinyc: WASM malloc returned null');
    return ptr;
  }

  _free(ptr) {
    const free = this._rawFn('free');
    if (typeof free === 'function' && ptr) free(ptr);
  }

  _allocCString(str) {
    const bytes = textEncoder.encode(str + '\0');
    const ptr = this._alloc(bytes.length);
    this._mem().set(bytes, ptr);
    return ptr;
  }

  _callRaw(name, argTypes, args) {
    const fn = this._rawFn(name);
    const ptrs = [];
    try {
      const conv = args.map((arg, i) => {
        if (argTypes[i] === 'string') {
          const p = this._allocCString(arg);
          ptrs.push(p);
          return p;
        }
        return arg;
      });
      return fn(...conv);
    } finally {
      for (const p of ptrs) this._free(p);
    }
  }

  /** Call the exported main / tinyc_main with a fully assembled argv.
   *  argvStrings[0] is the program name slot, already filled by the
   *  caller. tinyc_main is preferred when both are exported. */
  callMain(argvStrings) {
    const entry = this.has('tinyc_main') ? 'tinyc_main' : 'main';
    this.requireExport(entry);
    const argc = argvStrings.length;
    if (this.mode === 'mock') return this.native[entry](argc, [...argvStrings]);
    if (this.mode === 'emscripten') return this._callMainEmscripten(entry, argvStrings);
    return this._callMainRaw(entry, argvStrings);
  }

  _callMainRaw(entry, argvStrings) {
    const fn = this._rawFn(entry);
    const strPtrs = argvStrings.map((s) => this._allocCString(s));
    const argvPtr = this._alloc((argvStrings.length + 1) * 4);
    try {
      const view = new DataView(this.native.memory.buffer);
      strPtrs.forEach((p, i) => view.setUint32(argvPtr + i * 4, p, true));
      view.setUint32(argvPtr + argvStrings.length * 4, 0, true);
      return fn(argvStrings.length, argvPtr);
    } finally {
      for (const p of strPtrs) this._free(p);
      this._free(argvPtr);
    }
  }

  _callMainEmscripten(entry, argvStrings) {
    const n = this.native;
    if (typeof n._malloc !== 'function' || !n.HEAPU8) {
      throw new TinycError(
        'tinyc: Emscripten module must export _malloc and HEAPU8 to assemble argv'
      );
    }
    const strPtrs = argvStrings.map((s) => {
      const bytes = textEncoder.encode(s + '\0');
      const p = n._malloc(bytes.length);
      n.HEAPU8.set(bytes, p);
      return p;
    });
    const argvPtr = n._malloc((argvStrings.length + 1) * 4);
    try {
      const view = new DataView(n.HEAPU8.buffer);
      strPtrs.forEach((p, i) => view.setUint32(argvPtr + i * 4, p, true));
      view.setUint32(argvPtr + argvStrings.length * 4, 0, true);
      const fn = n['_' + entry];
      return fn(argvStrings.length, argvPtr);
    } finally {
      for (const p of strPtrs) n._free(p);
      n._free(argvPtr);
    }
  }
}

// ---------------------------------------------------------------------
// Running compiled wasm32 products
//
// A WebAssembly module cannot instantiate another WebAssembly module
// from inside itself — instantiation is a host capability. So for
// the wasm32 target, "run" does not go through the compiler module
// at all (native TCC provides no tcc_run for the wasm target): this
// glue layer takes the compiled product's bytes, instantiates them
// with the WebAssembly API, and calls the entry point. The instance
// gets a minimal WASI shim (wasi_snapshot_preview1) assembled here;
// proc_exit is turned into a WasiExit exception that the runner
// catches and reports as an exit code — it never terminates the host.
//
// runWasmModule(bytes, options) is async (WebAssembly.compile);
// runWasmModuleSync(bytes, options) uses WebAssembly.Module /
// Instance directly and is the variant used inside Workers and by
// the synchronous Tinyc / TinycState run paths below.
//
// options:
//   args      program arguments. For _start modules this is the WASI
//             argv (args[0] is the program name slot); for a named
//             entry it is the default argument list (see callArgs).
//   callArgs  arguments for a named entry, overriding args.
//   entry     export name to call instead of _start. Its return
//             value is returned as-is (function style).
//   env       object of environment variables for environ_get.
//   imports   extra import objects, merged as-is over the WASI shim
//             (a same-named entry replaces the shim's).
//   io        { out, err } receiving Uint8Array chunks from fd_write
//             on fd 1 / 2. Defaults decode to console.log/error.
//   stdin     Uint8Array (or string) served by fd_read on fd 0.
//   shims     per-run custom shims: { name: fn } (module "env") or
//             { "module.name": fn } for any other import module.
//   heapBase  heap start for the default shims' allocator.
//   fileSystem backing store for the stdio file functions
//             (fopen & family): { read(path) -> Uint8Array|null,
//             write(path, bytes), remove(path) -> boolean }.
//             Runs made through an instance share that
//             instance's virtual FS; without one the shims use
//             a private in-memory file space.
// Without options.entry: if the module exports _start it is called
// (command style) and the result is { exitCode }; a normal return
// from _start means exit code 0.
//
// Imports are assembled in layers; for the same module.name, a later
// layer replaces an earlier one:
//   1. built-in WASI shim (wasi_snapshot_preview1)
//   2. default libc shims (runtime-shims.mjs, module "env")
//   3. package-global shims (registerGlobalShim / registerGlobalShims)
//   4. instance shims (Tinyc.registerShim; only for runs made
//      through an instance)
//   5. per-run options.shims
//   6. options.imports, merged as-is (raw escape hatch)
// A registered shim is called as fn(ctx, ...cArgs). ctx exposes the
// running instance: { memory(), u8(), readCString(ptr),
// writeCString(ptr, str), readBytes(ptr, len),
// writeBytes(ptr, bytes), io }, where io is
// the run's byte IO. C arguments arrive in their wasm types (i32 /
// f32 / f64 as numbers, i64 as BigInt) and the return value goes
// back the same way — an i64 result must be returned as a BigInt.
// The JS function declares no signature: the engine coerces the
// arguments and the return value to the import type the module
// itself declares.
//
// Before instantiation, the module's required imports
// (WebAssembly.Module.imports) are diffed against the assembled
// importObject. Anything missing throws TinycMissingImportError
// listing every missing module.name, instead of surfacing the
// engine's raw LinkError.
// ---------------------------------------------------------------------

export class WasiExit extends Error {
  constructor(code) {
    super(`tinyc: wasi proc_exit(${code})`);
    this.name = 'WasiExit';
    this.exitCode = code;
  }
}

const WASI_ERRNO = {
  SUCCESS: 0, '2BIG': 1, ACCES: 2, ADDRINUSE: 3, ADDRNOTAVAIL: 4,
  AFNOSUPPORT: 5, AGAIN: 6, ALREADY: 7, BADF: 8, BADMSG: 9,
  BUSY: 10, CANCELED: 11, CHILD: 12, CONNABORTED: 13,
  CONNREFUSED: 14, CONNRESET: 15, DEADLK: 16, DESTADDRREQ: 17,
  DOM: 18, DQUOT: 19, EXIST: 20, FAULT: 21, FBIG: 22,
  HOSTUNREACH: 23, IDRM: 24, ILSEQ: 25, INPROGRESS: 26, INTR: 27,
  INVAL: 28, IO: 29, ISCONN: 30, ISDIR: 31, LOOP: 32, MFILE: 33,
  MLINK: 34, MSGSIZE: 35, MULTIHOP: 36, NAMETOOLONG: 37,
  NETDOWN: 38, NETRESET: 39, NETUNREACH: 40, NFILE: 41,
  NOBUFS: 42, NODEV: 43, NOENT: 44, NOEXEC: 45, NOLCK: 46,
  NOLINK: 47, NOMEM: 48, NOMSG: 49, NOPROTOOPT: 50, NOSPC: 51,
  NOSYS: 52, NOTCONN: 53, NOTDIR: 54, NOTEMPTY: 55,
  NOTRECOVERABLE: 56, NOTSOCK: 57, NOTSUP: 58, NOTTY: 59,
  NXIO: 60, OVERFLOW: 61, OWNERDEAD: 62, PERM: 63, PIPE: 64,
  PROTO: 65, PROTONOSUPPORT: 66, PROTOTYPE: 67, RANGE: 68,
  ROFS: 69, SPIPE: 70, SRCH: 71, STALE: 72, TIMEDOUT: 73,
  TXTBSY: 74, XDEV: 75, NOTCAPABLE: 76,
};
const WASI_RIGHTS_FD_READ = 1n << 1n;
const WASI_RIGHTS_FD_WRITE = 1n << 6n;
// preview1 rights bits (wasi/api.h), as BigInt masks for fdstat.
const WASI_RIGHTS = {
  FD_DATASYNC: 1n << 0n, FD_READ: 1n << 1n, FD_SEEK: 1n << 2n,
  FD_FDSTAT_SET_FLAGS: 1n << 3n, FD_SYNC: 1n << 4n, FD_TELL: 1n << 5n,
  FD_WRITE: 1n << 6n, FD_ADVISE: 1n << 7n, FD_ALLOCATE: 1n << 8n,
  PATH_CREATE_DIRECTORY: 1n << 9n, PATH_CREATE_FILE: 1n << 10n,
  PATH_LINK_SOURCE: 1n << 11n, PATH_LINK_TARGET: 1n << 12n,
  PATH_OPEN: 1n << 13n, FD_READDIR: 1n << 14n, PATH_READLINK: 1n << 15n,
  PATH_RENAME_SOURCE: 1n << 16n, PATH_RENAME_TARGET: 1n << 17n,
  PATH_FILESTAT_GET: 1n << 18n, PATH_FILESTAT_SET_SIZE: 1n << 19n,
  PATH_FILESTAT_SET_TIMES: 1n << 20n, FD_FILESTAT_GET: 1n << 21n,
  FD_FILESTAT_SET_SIZE: 1n << 22n, FD_FILESTAT_SET_TIMES: 1n << 23n,
  FD_FDSTAT_SET_RIGHTS: 1n << 24n, PATH_REMOVE_DIRECTORY: 1n << 25n,
  PATH_UNLINK_FILE: 1n << 26n, POLL_FD_READWRITE: 1n << 27n,
  SOCK_SHUTDOWN: 1n << 28n, SOCK_ACCEPT: 1n << 29n,
};
const WASI_FILE_RIGHTS =
  WASI_RIGHTS.FD_DATASYNC | WASI_RIGHTS.FD_READ | WASI_RIGHTS.FD_SEEK |
  WASI_RIGHTS.FD_FDSTAT_SET_FLAGS | WASI_RIGHTS.FD_SYNC |
  WASI_RIGHTS.FD_TELL | WASI_RIGHTS.FD_WRITE | WASI_RIGHTS.FD_ADVISE |
  WASI_RIGHTS.FD_ALLOCATE | WASI_RIGHTS.FD_FILESTAT_GET |
  WASI_RIGHTS.FD_FILESTAT_SET_SIZE | WASI_RIGHTS.FD_FILESTAT_SET_TIMES |
  WASI_RIGHTS.FD_FDSTAT_SET_RIGHTS | WASI_RIGHTS.POLL_FD_READWRITE;
const WASI_DIR_RIGHTS =
  WASI_RIGHTS.FD_FDSTAT_SET_FLAGS | WASI_RIGHTS.FD_SYNC |
  WASI_RIGHTS.FD_FILESTAT_GET | WASI_RIGHTS.FD_FDSTAT_SET_RIGHTS |
  WASI_RIGHTS.FD_READDIR;
const WASI_DIR_RIGHTS_INHERITING =
  WASI_DIR_RIGHTS | WASI_FILE_RIGHTS |
  WASI_RIGHTS.PATH_CREATE_DIRECTORY | WASI_RIGHTS.PATH_CREATE_FILE |
  WASI_RIGHTS.PATH_LINK_SOURCE | WASI_RIGHTS.PATH_LINK_TARGET |
  WASI_RIGHTS.PATH_OPEN | WASI_RIGHTS.PATH_READLINK |
  WASI_RIGHTS.PATH_RENAME_SOURCE | WASI_RIGHTS.PATH_RENAME_TARGET |
  WASI_RIGHTS.PATH_FILESTAT_GET | WASI_RIGHTS.PATH_FILESTAT_SET_SIZE |
  WASI_RIGHTS.PATH_FILESTAT_SET_TIMES |
  WASI_RIGHTS.PATH_REMOVE_DIRECTORY | WASI_RIGHTS.PATH_UNLINK_FILE;
const WASI_FILETYPE = {
  UNKNOWN: 0, BLOCK_DEVICE: 1, CHARACTER_DEVICE: 2, DIRECTORY: 3,
  REGULAR_FILE: 4, SOCKET_DGRAM: 5, SOCKET_STREAM: 6, SYMBOLIC_LINK: 7,
};

/** The wasi_snapshot_preview1 shim: the whole preview1 function
 *  table, so a module's declared import list always reconciles
 *  against it by name. args/environ/clock/random/proc_exit are
 *  served from the options; the fd layer is the process's one
 *  file space (options.fileSystem — the same store contract the
 *  env shims use): fds 0-2 are the byte io, fd 3 is a preopen of
 *  the store root, and path/fd calls operate on the store's
 *  files. Without a fileSystem the fd layer is stdio only and
 *  the file calls answer NOSYS. A few entries have no facility
 *  in this host at all — sockets (the net layer serves the env
 *  ABI, not WASI socket fds), links (the store has no aliasing),
 *  signals (no delivery) — and answer NOSYS as their defined
 *  behavior; timestamps are accepted but not stored (the store
 *  keeps no metadata). */
function createDefaultByteIO() {
  const outDec = new TextDecoder();
  const errDec = new TextDecoder();
  return {
    out: (bytes) => console.log(outDec.decode(bytes, { stream: true })),
    err: (bytes) => console.error(errDec.decode(bytes, { stream: true })),
  };
}

function createWasiShim(options, holder, io) {
  const argv = (options.args ?? []).map(String);
  const envPairs = Object.entries(options.env ?? {}).map(([k, v]) => `${k}=${v}`);
  let stdin = options.stdin ?? new Uint8Array(0);
  if (typeof stdin === 'string') stdin = textEncoder.encode(stdin);
  let stdinPos = 0;
  const store = options.fileSystem ?? null;

  const mem = () => holder.memory;
  const view = () => new DataView(mem().buffer);
  const bytes = () => new Uint8Array(mem().buffer);

  // Write a (char**) array at ptrAddr plus the NUL-terminated strings
  // themselves at bufAddr; returns total string bytes written.
  function writeStringTable(ptrAddr, bufAddr, strings) {
    const v = view();
    const m = bytes();
    let offset = 0;
    strings.forEach((s, i) => {
      const encoded = textEncoder.encode(s + '\0');
      v.setUint32(ptrAddr + i * 4, bufAddr + offset, true);
      m.set(encoded, bufAddr + offset);
      offset += encoded.length;
    });
    return offset;
  }
  const stringTableSize = (strings) =>
    strings.reduce((n, s) => n + textEncoder.encode(s).length + 1, 0);

  // -- the fd table ---------------------------------------------------
  // Entries: { kind: 'stdin'|'stdout'|'stderr' } for the byte io,
  // { kind: 'dir', path } and { kind: 'file', path, offset,
  // append, data } over the store. A file's bytes are held in
  // `data` and written through to the store on every mutation,
  // so the host and the env-shim layer see guest writes without
  // waiting for close. Directories exist as path prefixes of
  // files, plus the explicit set below for created empty ones.
  const fds = new Map();
  fds.set(0, { kind: 'stdin' });
  fds.set(1, { kind: 'stdout' });
  fds.set(2, { kind: 'stderr' });
  if (store) fds.set(3, { kind: 'dir', path: '/' });
  let nextFd = 4;
  const dirs = new Set(['/']);

  const isFilePath = (p) => store !== null && store.read(p) !== null;
  function dirChildren(p) {
    // name -> isDir, for the immediate children of directory p.
    const out = new Map();
    if (!store) return out;
    const prefix = p === '/' ? '/' : `${p}/`;
    const listed = store.list(p) ?? [];
    for (const item of listed) {
      let rel = item.startsWith(prefix) ? item.slice(prefix.length) : item;
      if (!rel) continue;
      const slash = rel.indexOf('/');
      if (slash >= 0) {
        out.set(rel.slice(0, slash), true);
      } else if (!out.has(rel)) {
        out.set(rel, false);
      }
    }
    for (const d of dirs) {
      if (d === p) continue;
      const parent = d.slice(0, d.lastIndexOf('/')) || '/';
      if (parent === p) out.set(d.slice(d.lastIndexOf('/') + 1), true);
    }
    return out;
  }
  const isDirPath = (p) =>
    store !== null &&
    (p === '/' || dirs.has(p) || dirChildren(p).size > 0);
  // Resolve `path` against the directory `base`, lexically: '.'
  // is dropped, '..' pops — but never above `base` itself (the
  // capability rule); an escape answers null.
  function resolvePath(base, path) {
    const parts = base === '/' ? [] : base.split('/').filter(Boolean);
    const floor = parts.length;
    for (const seg of path.split('/')) {
      if (seg === '' || seg === '.') continue;
      if (seg === '..') {
        if (parts.length <= floor) return null;
        parts.pop();
      } else {
        parts.push(seg);
      }
    }
    return `/${parts.join('/')}`;
  }
  const readGuestString = (ptr, len) =>
    textDecoder.decode(bytes().subarray(ptr, ptr + len));
  function inoOf(p) {
    let h = 0x811c9dc5;
    for (let i = 0; i < p.length; i++) {
      h ^= p.charCodeAt(i);
      h = Math.imul(h, 0x01000193);
    }
    return h >>> 0;
  }
  function fileData(e) {
    if (e.data === null) {
      const b = store.read(e.path);
      e.data = b ? b.slice() : new Uint8Array(0);
    }
    return e.data;
  }
  function flushFile(e) {
    if (e.data !== null) store.write(e.path, e.data);
  }
  function writeFilestat(ptr, filetype, size, ino) {
    const v = view();
    const m = bytes();
    m.fill(0, ptr, ptr + 64);
    v.setBigUint64(ptr + 8, BigInt(ino), true);
    m[ptr + 16] = filetype;
    v.setBigUint64(ptr + 24, 1n, true);
    v.setBigUint64(ptr + 32, BigInt(size), true);
  }
  function writeFdstat(ptr, filetype, flags, rightsBase, rightsInheriting) {
    const v = view();
    const m = bytes();
    m.fill(0, ptr, ptr + 24);
    m[ptr] = filetype;
    v.setUint16(ptr + 2, flags, true);
    v.setBigUint64(ptr + 8, rightsBase, true);
    v.setBigUint64(ptr + 16, rightsInheriting, true);
  }
  function iovecs(iovs, iovsLen) {
    const v = view();
    const out = [];
    for (let i = 0; i < iovsLen; i++) {
      out.push([v.getUint32(iovs + i * 8, true),
                v.getUint32(iovs + i * 8 + 4, true)]);
    }
    return out;
  }
  // Read from a file entry at `at` (its offset when at is null),
  // scattering into the iovecs; returns the byte count.
  function readFileInto(e, iovs, iovsLen, at) {
    const m = bytes();
    const data = fileData(e);
    let pos = at === null ? e.offset : at;
    let total = 0;
    for (const [ptr, len] of iovecs(iovs, iovsLen)) {
      const n = Math.max(0, Math.min(len, data.length - pos));
      if (n > 0) m.set(data.subarray(pos, pos + n), ptr);
      pos += n;
      total += n;
      if (n < len) break;
    }
    if (at === null) e.offset = pos;
    return total;
  }
  // Write to a file entry at `at` (its offset when at is null,
  // its end when the entry is append-mode), gathering from the
  // iovecs; writes through to the store. Returns the count.
  function writeFileFrom(e, iovs, iovsLen, at) {
    const m = bytes();
    let pos = at === null ? (e.append ? fileData(e).length : e.offset) : at;
    let total = 0;
    for (const [ptr, len] of iovecs(iovs, iovsLen)) {
      if (len === 0) continue;
      let data = fileData(e);
      if (pos + len > data.length) {
        const grown = new Uint8Array(pos + len);
        grown.set(data);
        e.data = grown;
        data = grown;
      }
      data.set(m.subarray(ptr, ptr + len), pos);
      pos += len;
      total += len;
    }
    if (total > 0) flushFile(e);
    if (at === null) e.offset = pos;
    return total;
  }

  const E = WASI_ERRNO;
  return {
    args_sizes_get(argcPtr, argvBufSizePtr) {
      if (!mem()) return E.FAULT;
      const v = view();
      v.setUint32(argcPtr, argv.length, true);
      v.setUint32(argvBufSizePtr, stringTableSize(argv), true);
      return E.SUCCESS;
    },

    args_get(argvPtr, bufPtr) {
      if (!mem()) return E.FAULT;
      writeStringTable(argvPtr, bufPtr, argv);
      return E.SUCCESS;
    },

    environ_sizes_get(countPtr, sizePtr) {
      if (!mem()) return E.FAULT;
      const v = view();
      v.setUint32(countPtr, envPairs.length, true);
      v.setUint32(sizePtr, stringTableSize(envPairs), true);
      return E.SUCCESS;
    },

    environ_get(envPtr, bufPtr) {
      if (!mem()) return E.FAULT;
      writeStringTable(envPtr, bufPtr, envPairs);
      return E.SUCCESS;
    },

    clock_res_get(id, resultPtr) {
      if (!mem()) return E.FAULT;
      // Date.now resolves to milliseconds, performance.now to
      // about a microsecond; the cpu-time clocks share the
      // monotonic source.
      view().setBigUint64(resultPtr, id === 0 ? 1000000n : 1000n, true);
      return E.SUCCESS;
    },

    clock_time_get(id, _precision, resultPtr) {
      if (!mem()) return E.FAULT;
      const nowNs = id === 0
        ? BigInt(Date.now()) * 1_000_000n
        : BigInt(Math.round(performance.now() * 1_000_000));
      view().setBigUint64(resultPtr, nowNs, true);
      return E.SUCCESS;
    },

    fd_advise(fd, _offset, _len, _advice) {
      return fds.has(fd) ? E.SUCCESS : E.BADF;
    },

    fd_allocate(fd, offset, len) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (e.kind !== 'file') return E.INVAL;
      const end = Number(offset) + Number(len);
      const data = fileData(e);
      if (end > data.length) {
        const grown = new Uint8Array(end);
        grown.set(data);
        e.data = grown;
        flushFile(e);
      }
      return E.SUCCESS;
    },

    fd_close(fd) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (e.kind === 'file') flushFile(e);
      if (fd > 2) fds.delete(fd);
      return E.SUCCESS;
    },

    fd_datasync(fd) {
      return fds.has(fd) ? E.SUCCESS : E.BADF;
    },

    fd_fdstat_get(fd, ptr) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (!mem()) return E.FAULT;
      if (e.kind === 'stdin') {
        writeFdstat(ptr, WASI_FILETYPE.CHARACTER_DEVICE, 0,
          WASI_RIGHTS.FD_READ, 0n);
      } else if (e.kind === 'stdout' || e.kind === 'stderr') {
        writeFdstat(ptr, WASI_FILETYPE.CHARACTER_DEVICE, 0,
          WASI_RIGHTS.FD_WRITE, 0n);
      } else if (e.kind === 'dir') {
        writeFdstat(ptr, WASI_FILETYPE.DIRECTORY, 0,
          WASI_DIR_RIGHTS, WASI_DIR_RIGHTS_INHERITING);
      } else {
        writeFdstat(ptr, WASI_FILETYPE.REGULAR_FILE,
          e.append ? 1 : 0, WASI_FILE_RIGHTS, 0n);
      }
      return E.SUCCESS;
    },

    fd_fdstat_set_flags(fd, flags) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (e.kind === 'file') e.append = (flags & 1) !== 0;
      return E.SUCCESS;
    },

    fd_fdstat_set_rights(fd, _base, _inheriting) {
      return fds.has(fd) ? E.SUCCESS : E.BADF;
    },

    fd_filestat_get(fd, ptr) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (!mem()) return E.FAULT;
      if (e.kind === 'file') {
        writeFilestat(ptr, WASI_FILETYPE.REGULAR_FILE,
          fileData(e).length, inoOf(e.path));
      } else if (e.kind === 'dir') {
        writeFilestat(ptr, WASI_FILETYPE.DIRECTORY, 0, inoOf(e.path));
      } else {
        writeFilestat(ptr, WASI_FILETYPE.CHARACTER_DEVICE, 0, 0);
      }
      return E.SUCCESS;
    },

    fd_filestat_set_size(fd, size) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (e.kind !== 'file') return E.INVAL;
      const n = Number(size);
      const data = fileData(e);
      if (n !== data.length) {
        const next = new Uint8Array(n);
        next.set(data.subarray(0, Math.min(n, data.length)));
        e.data = next;
        flushFile(e);
      }
      if (e.offset > n) e.offset = n;
      return E.SUCCESS;
    },

    fd_filestat_set_times(fd, _atim, _mtim, _fstflags) {
      // Accepted; the store keeps no timestamps.
      return fds.has(fd) ? E.SUCCESS : E.BADF;
    },

    fd_pread(fd, iovs, iovsLen, offset, nreadPtr) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (!mem()) return E.FAULT;
      if (e.kind === 'dir') return E.ISDIR;
      if (e.kind !== 'file') return E.BADF;
      const n = readFileInto(e, iovs, iovsLen, Number(offset));
      view().setUint32(nreadPtr, n, true);
      return E.SUCCESS;
    },

    fd_prestat_get(fd, ptr) {
      const e = fds.get(fd);
      if (!e || e.kind !== 'dir' || fd !== 3) return E.BADF;
      if (!mem()) return E.FAULT;
      const v = view();
      bytes()[ptr] = 0; // PREOPENTYPE_DIR
      v.setUint32(ptr + 4, 1, true); // the name "." is one byte
      return E.SUCCESS;
    },

    fd_prestat_dir_name(fd, pathPtr, _len) {
      const e = fds.get(fd);
      if (!e || e.kind !== 'dir' || fd !== 3) return E.BADF;
      if (!mem()) return E.FAULT;
      bytes()[pathPtr] = 0x2e; // "."
      return E.SUCCESS;
    },

    fd_pwrite(fd, iovs, iovsLen, offset, nwrittenPtr) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (!mem()) return E.FAULT;
      if (e.kind === 'dir') return E.ISDIR;
      if (e.kind !== 'file') return E.BADF;
      const n = writeFileFrom(e, iovs, iovsLen, Number(offset));
      view().setUint32(nwrittenPtr, n, true);
      return E.SUCCESS;
    },

    fd_read(fd, iovs, iovsLen, nreadPtr) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (!mem()) return E.FAULT;
      const v = view();
      if (e.kind === 'stdin') {
        const m = bytes();
        let total = 0;
        for (let i = 0; i < iovsLen && stdinPos < stdin.length; i++) {
          const ptr = v.getUint32(iovs + i * 8, true);
          const len = v.getUint32(iovs + i * 8 + 4, true);
          const n = Math.min(len, stdin.length - stdinPos);
          m.set(stdin.subarray(stdinPos, stdinPos + n), ptr);
          stdinPos += n;
          total += n;
        }
        v.setUint32(nreadPtr, total, true);
        return E.SUCCESS;
      }
      if (e.kind === 'dir') return E.ISDIR;
      if (e.kind !== 'file') return E.BADF;
      const n = readFileInto(e, iovs, iovsLen, null);
      v.setUint32(nreadPtr, n, true);
      return E.SUCCESS;
    },

    fd_readdir(fd, bufPtr, bufLen, cookie, bufusedPtr) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (!mem()) return E.FAULT;
      if (e.kind !== 'dir') return E.NOTDIR;
      const children = dirChildren(e.path);
      const names = ['.', '..', ...children.keys()];
      const v = view();
      const m = bytes();
      let written = 0;
      const start = Number(cookie);
      for (let i = start; i < names.length; i++) {
        const name = names[i];
        const isDir = name === '.' || name === '..' ||
          children.get(name) === true;
        const nameBytes = textEncoder.encode(name);
        const need = 24 + nameBytes.length;
        if (written + need > bufLen) {
          if (written === 0 && bufLen > 24) {
            // The first entry alone exceeds the buffer: write
            // it truncated, as the spec provides.
            v.setBigUint64(bufPtr, BigInt(i + 1), true);
            v.setBigUint64(bufPtr + 8,
              BigInt(inoOf(`${e.path}/${name}`)), true);
            v.setUint32(bufPtr + 16, nameBytes.length, true);
            m[bufPtr + 20] = isDir
              ? WASI_FILETYPE.DIRECTORY : WASI_FILETYPE.REGULAR_FILE;
            m.set(nameBytes.subarray(0, bufLen - 24), bufPtr + 24);
            written = bufLen;
          }
          break;
        }
        const at = bufPtr + written;
        v.setBigUint64(at, BigInt(i + 1), true);
        v.setBigUint64(at + 8, BigInt(inoOf(`${e.path}/${name}`)), true);
        v.setUint32(at + 16, nameBytes.length, true);
        m[at + 20] = isDir
          ? WASI_FILETYPE.DIRECTORY : WASI_FILETYPE.REGULAR_FILE;
        m.set(nameBytes, at + 24);
        written += need;
      }
      v.setUint32(bufusedPtr, written, true);
      return E.SUCCESS;
    },

    fd_renumber(from, to) {
      const e = fds.get(from);
      if (!e) return E.BADF;
      if (from !== to) {
        fds.set(to, e);
        fds.delete(from);
        if (to >= nextFd) nextFd = to + 1;
      }
      return E.SUCCESS;
    },

    fd_seek(fd, offset, whence, newoffsetPtr) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (!mem()) return E.FAULT;
      const v = view();
      if (e.kind !== 'file') {
        v.setBigUint64(newoffsetPtr, 0n, true);
        return E.SPIPE; // stdio and directories are not seekable
      }
      const base = whence === 0 ? 0
        : whence === 1 ? e.offset : fileData(e).length;
      const next = base + Number(offset);
      if (next < 0) return E.INVAL;
      e.offset = next;
      v.setBigUint64(newoffsetPtr, BigInt(next), true);
      return E.SUCCESS;
    },

    fd_sync(fd) {
      return fds.has(fd) ? E.SUCCESS : E.BADF;
    },

    fd_tell(fd, resultPtr) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (!mem()) return E.FAULT;
      if (e.kind !== 'file') return E.SPIPE;
      view().setBigUint64(resultPtr, BigInt(e.offset), true);
      return E.SUCCESS;
    },

    fd_write(fd, iovs, iovsLen, nwrittenPtr) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (!mem()) return E.FAULT;
      const v = view();
      if (e.kind === 'stdout' || e.kind === 'stderr') {
        const m = bytes();
        const chunks = [];
        let total = 0;
        for (let i = 0; i < iovsLen; i++) {
          const ptr = v.getUint32(iovs + i * 8, true);
          const len = v.getUint32(iovs + i * 8 + 4, true);
          chunks.push(m.slice(ptr, ptr + len)); // copy: memory may move
          total += len;
        }
        const merged = new Uint8Array(total);
        let at = 0;
        for (const c of chunks) { merged.set(c, at); at += c.length; }
        (e.kind === 'stdout' ? io.out : io.err)(merged);
        v.setUint32(nwrittenPtr, total, true);
        return E.SUCCESS;
      }
      if (e.kind === 'dir') return E.ISDIR;
      if (e.kind !== 'file') return E.BADF;
      const n = writeFileFrom(e, iovs, iovsLen, null);
      v.setUint32(nwrittenPtr, n, true);
      return E.SUCCESS;
    },

    path_create_directory(fd, pathPtr, pathLen) {
      if (!store) return E.NOSYS;
      const dir = fds.get(fd);
      if (!dir) return E.BADF;
      if (dir.kind !== 'dir') return E.NOTDIR;
      if (!mem()) return E.FAULT;
      const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
      if (resolved === null) return E.NOTCAPABLE;
      if (isDirPath(resolved) || isFilePath(resolved)) return E.EXIST;
      dirs.add(resolved);
      return E.SUCCESS;
    },

    path_filestat_get(fd, _flags, pathPtr, pathLen, ptr) {
      if (!store) return E.NOSYS;
      const dir = fds.get(fd);
      if (!dir) return E.BADF;
      if (dir.kind !== 'dir') return E.NOTDIR;
      if (!mem()) return E.FAULT;
      const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
      if (resolved === null) return E.NOTCAPABLE;
      if (isFilePath(resolved)) {
        writeFilestat(ptr, WASI_FILETYPE.REGULAR_FILE,
          store.read(resolved).length, inoOf(resolved));
        return E.SUCCESS;
      }
      if (isDirPath(resolved)) {
        writeFilestat(ptr, WASI_FILETYPE.DIRECTORY, 0, inoOf(resolved));
        return E.SUCCESS;
      }
      return E.NOENT;
    },

    path_filestat_set_times(fd, _flags, pathPtr, pathLen, _atim, _mtim, _flags2) {
      if (!store) return E.NOSYS;
      const dir = fds.get(fd);
      if (!dir) return E.BADF;
      if (dir.kind !== 'dir') return E.NOTDIR;
      if (!mem()) return E.FAULT;
      const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
      if (resolved === null) return E.NOTCAPABLE;
      // Accepted; the store keeps no timestamps.
      return (isFilePath(resolved) || isDirPath(resolved))
        ? E.SUCCESS : E.NOENT;
    },

    path_link(_fd1, _f1, _p1, _l1, _fd2, _f2, _p2, _l2) {
      return E.NOSYS; // the store has no aliasing
    },

    path_open(dirfd, _dirflags, pathPtr, pathLen, oflags,
              _rightsBase, _rightsInheriting, fdflags, resultPtr) {
      if (!store) return E.NOSYS;
      const dir = fds.get(dirfd);
      if (!dir) return E.BADF;
      if (dir.kind !== 'dir') return E.NOTDIR;
      if (!mem()) return E.FAULT;
      const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
      if (resolved === null) return E.NOTCAPABLE;
      const wantDir = (oflags & 2) !== 0;
      const existsFile = isFilePath(resolved);
      const existsDir = isDirPath(resolved);
      if (existsDir && !wantDir) return E.ISDIR;
      if (existsFile && wantDir) return E.NOTDIR;
      if (!existsFile && !existsDir) {
        if ((oflags & 1) === 0) return E.NOENT;
        if (wantDir) {
          dirs.add(resolved);
        } else {
          store.write(resolved, new Uint8Array(0));
        }
      } else if ((oflags & 1) !== 0 && (oflags & 4) !== 0) {
        return E.EXIST;
      }
      let fd = nextFd;
      while (fds.has(fd)) fd++;
      nextFd = fd + 1;
      if (wantDir || existsDir) {
        fds.set(fd, { kind: 'dir', path: resolved });
      } else {
        const e = {
          kind: 'file', path: resolved, offset: 0,
          append: (fdflags & 1) !== 0, data: null,
        };
        fds.set(fd, e);
        if ((oflags & 8) !== 0) { // TRUNC
          e.data = new Uint8Array(0);
          flushFile(e);
        }
      }
      view().setUint32(resultPtr, fd, true);
      return E.SUCCESS;
    },

    path_readlink(_fd, _p, _l, _buf, _bufLen, _nreadPtr) {
      return E.NOSYS; // the store has no symbolic links
    },

    path_remove_directory(fd, pathPtr, pathLen) {
      if (!store) return E.NOSYS;
      const dir = fds.get(fd);
      if (!dir) return E.BADF;
      if (dir.kind !== 'dir') return E.NOTDIR;
      if (!mem()) return E.FAULT;
      const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
      if (resolved === null) return E.NOTCAPABLE;
      if (resolved === '/') return E.PERM;
      if (!isDirPath(resolved)) {
        return isFilePath(resolved) ? E.NOTDIR : E.NOENT;
      }
      if (dirChildren(resolved).size > 0) return E.NOTEMPTY;
      dirs.delete(resolved);
      return E.SUCCESS;
    },

    path_rename(fd, pathPtr, pathLen, newFd, newPathPtr, newPathLen) {
      if (!store) return E.NOSYS;
      const dir = fds.get(fd);
      const dir2 = fds.get(newFd);
      if (!dir || !dir2) return E.BADF;
      if (dir.kind !== 'dir' || dir2.kind !== 'dir') return E.NOTDIR;
      if (!mem()) return E.FAULT;
      const src = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
      const dst = resolvePath(dir2.path, readGuestString(newPathPtr, newPathLen));
      if (src === null || dst === null) return E.NOTCAPABLE;
      if (isFilePath(src)) {
        if (isDirPath(dst)) return E.ISDIR;
        store.write(dst, store.read(src));
        store.remove(src);
        return E.SUCCESS;
      }
      if (isDirPath(src)) {
        if (isFilePath(dst)) return E.NOTDIR;
        const prefix = `${src}/`;
        const moved = [];
        for (const key of store.list('/') ?? []) {
          if (key.startsWith(prefix)) moved.push(key);
        }
        for (const key of moved) {
          store.write(dst + key.slice(src.length), store.read(key));
          store.remove(key);
        }
        for (const d of [...dirs]) {
          if (d === src || d.startsWith(prefix)) {
            dirs.delete(d);
            dirs.add(dst + d.slice(src.length));
          }
        }
        return E.SUCCESS;
      }
      return E.NOENT;
    },

    path_symlink(_p1, _l1, _fd, _p2, _l2) {
      return E.NOSYS; // the store has no symbolic links
    },

    path_unlink_file(fd, pathPtr, pathLen) {
      if (!store) return E.NOSYS;
      const dir = fds.get(fd);
      if (!dir) return E.BADF;
      if (dir.kind !== 'dir') return E.NOTDIR;
      if (!mem()) return E.FAULT;
      const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
      if (resolved === null) return E.NOTCAPABLE;
      if (!isFilePath(resolved)) {
        return isDirPath(resolved) ? E.ISDIR : E.NOENT;
      }
      store.remove(resolved);
      return E.SUCCESS;
    },

    poll_oneoff(inPtr, outPtr, nsubscriptions, nEventsPtr) {
      if (!mem()) return E.FAULT;
      const v = view();
      const m = bytes();
      let events = 0;
      for (let i = 0; i < nsubscriptions; i++) {
        const sub = inPtr + i * 48;
        const userdata = v.getBigUint64(sub, true);
        const type = m[sub + 8];
        let error = 0;
        let nbytes = 0n;
        let complete = false;
        if (type === 0) {
          // Clock: a synchronous shim cannot sleep; the
          // subscription completes immediately.
          complete = true;
        } else if (type === 1 || type === 2) {
          const fd = v.getUint32(sub + 16, true);
          const e = fds.get(fd);
          if (!e) {
            error = E.BADF;
            complete = true;
          } else if (type === 1) {
            if (e.kind === 'stdin') {
              complete = stdinPos < stdin.length;
              nbytes = BigInt(stdin.length - stdinPos);
            } else if (e.kind === 'file') {
              complete = true;
              nbytes = BigInt(Math.max(0, fileData(e).length - e.offset));
            } else if (e.kind === 'dir') {
              error = E.ISDIR;
              complete = true;
            } else {
              error = E.BADF;
              complete = true;
            }
          } else {
            if (e.kind === 'stdout' || e.kind === 'stderr' ||
                e.kind === 'file') {
              complete = true;
              nbytes = 1048576n;
            } else {
              error = E.BADF;
              complete = true;
            }
          }
        }
        if (!complete) continue;
        const out = outPtr + events * 32;
        v.setBigUint64(out, userdata, true);
        v.setUint16(out + 8, error, true);
        m[out + 10] = type;
        v.setBigUint64(out + 16, nbytes, true);
        v.setUint16(out + 24, 0, true);
        events++;
      }
      v.setUint32(nEventsPtr, events, true);
      return E.SUCCESS;
    },

    proc_exit(code) {
      throw new WasiExit(code);
    },

    proc_raise(_signal) {
      return E.NOSYS; // no signal delivery in this host
    },

    sched_yield() {
      return E.SUCCESS;
    },

    random_get(bufPtr, len) {
      if (!mem()) return E.FAULT;
      const m = bytes();
      const chunk = new Uint8Array(len);
      if (typeof globalThis.crypto?.getRandomValues === 'function') {
        for (let at = 0; at < len; at += 65536) {
          globalThis.crypto.getRandomValues(
            chunk.subarray(at, Math.min(at + 65536, len)));
        }
      } else {
        for (let i = 0; i < len; i++) chunk[i] = Math.floor(Math.random() * 256);
      }
      m.set(chunk, bufPtr);
      return E.SUCCESS;
    },

    sock_accept(_fd, _flags, _resultPtr) {
      return E.NOSYS; // no WASI socket facility in this host
    },

    sock_recv(_fd, _iovs, _iovsLen, _flags, _nreadPtr, _flagsPtr) {
      return E.NOSYS;
    },

    sock_send(_fd, _iovs, _iovsLen, _flags, _nsentPtr) {
      return E.NOSYS;
    },

    sock_shutdown(_fd, _how) {
      return E.NOSYS;
    },
  };
}

// ---------------------------------------------------------------------
// Custom shim registration
//
// A shim key is a bare name ("printf", served from the "env"
// module) or "module.name" for any other import module — including
// wasi_snapshot_preview1, whose built-in entries can be overridden
// the same way. Registrations live in Maps keyed by the canonical
// "module.name" form; registering the same key again replaces the
// previous function.
// ---------------------------------------------------------------------

const globalShimRegistry = new Map();

function splitShimKey(key) {
  const dot = key.indexOf('.');
  if (dot < 0) return { module: 'env', name: key };
  return { module: key.slice(0, dot), name: key.slice(dot + 1) };
}

function canonicalShimKey(key) {
  const { module, name } = splitShimKey(key);
  return `${module}.${name}`;
}

function setShimEntry(map, name, fn) {
  if (typeof name !== 'string' || name.length === 0) {
    throw new TinycError('tinyc: shim name must be a non-empty string');
  }
  if (typeof fn !== 'function') {
    throw new TinycError(`tinyc: shim "${name}" must be a function`);
  }
  map.set(canonicalShimKey(name), fn);
}

function shimEntriesOf(layer) {
  if (!layer) return [];
  if (layer instanceof Map) return [...layer.entries()];
  return Object.entries(layer);
}

/** Register a package-global shim: it applies to every later
 *  runWasmModule call and every instance run, until unregistered.
 *  Only the default shims sit below this layer. */
export function registerGlobalShim(name, fn) {
  setShimEntry(globalShimRegistry, name, fn);
}

/** Bulk form of registerGlobalShim: { name: fn, ... }. */
export function registerGlobalShims(shims) {
  for (const [name, fn] of shimEntriesOf(shims)) {
    setShimEntry(globalShimRegistry, name, fn);
  }
}

export function unregisterGlobalShim(name) {
  globalShimRegistry.delete(canonicalShimKey(name));
}

/** The ctx handed to every registered shim as its first argument.
 *  Memory access goes through the holder, which the runner fills
 *  after instantiation and before the entry point runs — so a shim
 *  can only ever be called with the memory in place. */
function createShimContext(holder, byteIO) {
  return {
    memory: () => holder.memory,
    u8: () => new Uint8Array(holder.memory.buffer),
    readCString(ptr, maxLength = 1 << 16) {
      const m = new Uint8Array(holder.memory.buffer);
      let end = ptr;
      while (end < m.length && end - ptr < maxLength && m[end] !== 0) end++;
      // Copy before decoding: a shared memory's views are
      // refused by TextDecoder (real-tier processes).
      return textDecoder.decode(m.slice(ptr, end));
    },
    writeCString(ptr, str) {
      const bytes = textEncoder.encode(str);
      const m = new Uint8Array(holder.memory.buffer);
      m.set(bytes, ptr);
      m[ptr + bytes.length] = 0;
      return bytes.length + 1;
    },
    readBytes(ptr, length) {
      return new Uint8Array(holder.memory.buffer).slice(ptr, ptr + length);
    },
    writeBytes(ptr, data) {
      new Uint8Array(holder.memory.buffer).set(data, ptr);
    },
    io: byteIO,
  };
}

function buildWasmImports(options, holder) {
  const defaults = createDefaultByteIO();
  const byteIO = {
    out: options.io?.out ?? defaults.out,
    err: options.io?.err ?? defaults.err,
    in: options.io?.in,
  };
  const imports = {};
  const put = (moduleName, name, value) => {
    (imports[moduleName] ??= {})[name] = value;
  };
  // Layer 1: built-in WASI shim.
  const wasi = createWasiShim(options, holder, byteIO);
  for (const [name, fn] of Object.entries(wasi)) {
    put('wasi_snapshot_preview1', name, fn);
  }
  // Layer 1.5: the libtcc1 unit's exports, when the instance
  // pre-instantiated it (the compiler's runtime helpers:
  // __divdi3 and family).  Every later layer overrides them.
  if (options._libtcc1) {
    for (const [name, fn] of Object.entries(options._libtcc1)) {
      if (typeof fn === 'function') put('env', name, fn);
    }
  }
  // Layer 2: default libc shims (module "env").
  const defaultShims = createDefaultShims({
    io: byteIO,
    holder,
    args: options.args,
    env: options.env,
    stdin: options.stdin,
    heapBase: options.heapBase,
    fileSystem: options.fileSystem,
  });
  for (const [moduleName, fns] of Object.entries(defaultShims)) {
    for (const [name, fn] of Object.entries(fns)) {
      // On the JSPI standalone path (options._jspiSuspend) the
      // async transport shims are supplied Suspending-wrapped,
      // exactly as the dylink import assembly wraps them for a
      // threaded process: the guest observes a plain synchronous
      // socket call and receives its resolved return value. Raw,
      // the call would hand the guest a promise object (read as
      // 0) and every transport operation would silently no-op.
      put(moduleName, name, options._jspiSuspend &&
        moduleName === 'env' && XPORT_ASYNC_SHIMS.has(name)
        ? new WebAssembly.Suspending(fn) : fn);
    }
  }
  // Layers 3-5: registered shims — package-global, then instance,
  // then per-run. Each is wrapped so it is called as fn(ctx, ...).
  const ctx = createShimContext(holder, byteIO);
  for (const layer of [globalShimRegistry, options._instanceShims, options.shims]) {
    for (const [key, fn] of shimEntriesOf(layer)) {
      const { module: moduleName, name } = splitShimKey(key);
      put(moduleName, name, (...cArgs) => fn(ctx, ...cArgs));
    }
  }
  // Layer 6: raw imports, as-is.
  for (const [moduleName, fns] of Object.entries(options.imports ?? {})) {
    for (const [name, value] of Object.entries(fns)) put(moduleName, name, value);
  }
  return imports;
}

/** Thrown before instantiation when a wasm product imports symbols
 *  that no import layer provides. `missing` is the full list of
 *  "module.name" strings; the message names the registration routes
 *  that can supply them. */
export class TinycMissingImportError extends TinycError {
  constructor(missing) {
    const list = missing.map((m) => `${m.module}.${m.name}`);
    super(
      `tinyc: wasm module imports are not satisfied: ${list.join(', ')}. ` +
      `Provide them as shims: runWasmModule(bytes, { shims: { name: fn } }), ` +
      `instance.registerShim(name, fn) / instance.registerShims({ ... }), or ` +
      `registerGlobalShim(name, fn); use a "module.name" key for imports ` +
      `outside the default "env" module.`
    );
    this.name = 'TinycMissingImportError';
    this.missing = list;
  }
}

function assertAllImportsSatisfied(module, imports) {
  const missing = [];
  for (const imp of WebAssembly.Module.imports(module)) {
    const provided = imports[imp.module]?.[imp.name];
    // A WebAssembly.Suspending wrapper is a valid function
    // import value but is not itself a function.
    const ok =
      imp.kind === 'function'
        ? typeof provided === 'function' ||
          (typeof WebAssembly.Suspending === 'function' &&
            provided instanceof WebAssembly.Suspending)
        : provided !== undefined;
    if (!ok) missing.push(imp);
  }
  if (missing.length > 0) throw new TinycMissingImportError(missing);
}

function runWasmInstance(instance, options, holder) {
  holder.memory = instance.exports.memory ?? null;
  holder.instance = instance;
  const exports = instance.exports;
  // The JSPI standalone path: the entry runs through
  // WebAssembly.promising so the Suspending-wrapped async shims
  // can suspend it; the result is a promise for the same shapes
  // the synchronous body below returns, with a guest exit
  // surfacing as a rejection carrying the exit error.
  if (options._jspiSuspend) {
    const onExit = (err) => {
      if (err instanceof WasiExit) return { exitCode: err.exitCode };
      if (err instanceof ShimExit) return { exitCode: err.exitCode };
      throw err;
    };
    if (options.entry !== undefined) {
      const fn = exports[options.entry];
      if (typeof fn !== 'function') {
        throw new TinycError(`tinyc: wasm module does not export "${options.entry}"`);
      }
      return WebAssembly.promising(fn)(
        ...(options.callArgs ?? options.args ?? [])).then(
        (value) => value, onExit);
    }
    if (typeof exports._start === 'function') {
      return WebAssembly.promising(exports._start)().then(
        () => ({ exitCode: 0 }), onExit);
    }
    throw new TinycError(
      'tinyc: wasm module exports no _start; pass options.entry to call an exported function'
    );
  }
  try {
    if (options.entry !== undefined) {
      const fn = exports[options.entry];
      if (typeof fn !== 'function') {
        throw new TinycError(`tinyc: wasm module does not export "${options.entry}"`);
      }
      return fn(...(options.callArgs ?? options.args ?? []));
    }
    if (typeof exports._start === 'function') {
      exports._start();
      return { exitCode: 0 };
    }
    throw new TinycError(
      'tinyc: wasm module exports no _start; pass options.entry to call an exported function'
    );
  } catch (err) {
    if (err instanceof WasiExit) return { exitCode: err.exitCode };
    if (err instanceof ShimExit) return { exitCode: err.exitCode };
    throw err;
  }
}

/** Whether this context can drive a guest through JSPI (the
 *  entry through WebAssembly.promising, async shims through
 *  WebAssembly.Suspending). */
function jspiAvailable() {
  return typeof WebAssembly.promising === 'function' &&
    typeof WebAssembly.Suspending === 'function';
}

/** Instantiate and run a compiled wasm32 product (async variant,
 *  built on WebAssembly.compile). See the section header above for
 *  the options and the entry conventions. Where the context has
 *  JSPI the run goes through the JSPI standalone path: the async
 *  transport shims are Suspending-wrapped and the entry is
 *  promising-driven, so a guest calling them observes ordinary
 *  synchronous calls with real return values. */
async function runWasmModule(bytes, options = {}) {
  const holder = { memory: null, instance: null };
  const runOptions = jspiAvailable()
    ? { ...options, _jspiSuspend: true } : options;
  const imports = buildWasmImports(runOptions, holder);
  const module = bytes instanceof WebAssembly.Module
    ? bytes
    : await WebAssembly.compile(bytes);
  assertAllImportsSatisfied(module, imports);
  const instance = await WebAssembly.instantiate(module, imports);
  return runWasmInstance(instance, runOptions, holder);
}

/** Synchronous variant of runWasmModule (WebAssembly.Module +
 *  WebAssembly.Instance). This is the variant used inside Workers
 *  and by TinycState.run / Tinyc.callMain below. */
function runWasmModuleSync(bytes, options = {}) {
  const holder = { memory: null, instance: null };
  const imports = buildWasmImports(options, holder);
  const module = bytes instanceof WebAssembly.Module
    ? bytes
    : new WebAssembly.Module(bytes);
  assertAllImportsSatisfied(module, imports);
  const instance = new WebAssembly.Instance(module, imports);
  return runWasmInstance(instance, options, holder);
}

/** The function exports of a libtcc1 unit file (its envelope
 *  text or bytes), instantiated on its own memory and table —
 *  the same private instance Tinyc._initLibtcc1 builds from
 *  the sysroot's unit for the standalone run paths, here from
 *  unit bytes a caller supplies (a runnable JS product carries
 *  the unit inside its file). Returns null when the bytes are
 *  not a wasm-kind unit or the unit fails to initialize: the
 *  helper names then stay missing imports, exactly as a
 *  sysroot without the unit leaves them. */
function libtcc1ExportsFromUnit(unit) {
  let lib;
  try {
    lib = libraryFromBytes('/sysroot/lib/libtcc1.tinyc.js',
      typeof unit === 'string' ? textEncoder.encode(unit) : unit);
  } catch {
    return null;
  }
  if (lib.meta.kind !== 'wasm') return null;
  const memory = new WebAssembly.Memory({
    initial: Math.max(1, Math.ceil(lib.meta.memSize / 65536)),
  });
  const table = new WebAssembly.Table({
    element: 'anyfunc', initial: lib.meta.tableSize,
  });
  let instance;
  try {
    instance = new WebAssembly.Instance(
      new WebAssembly.Module(lib.bodyBytes), {
        env: {
          memory,
          __indirect_function_table: table,
          __memory_base: new WebAssembly.Global({ value: 'i32' }, 0),
          __table_base: new WebAssembly.Global({ value: 'i32' }, 0),
        },
      });
  } catch {
    return null;
  }
  let rc;
  try {
    rc = instance.exports.__tinyc_dylink_init(0);
  } catch {
    return null;
  }
  if (rc !== 0) return null;
  const exports = {};
  for (const e of lib.meta.exports) {
    if (e.kind === 0 && typeof instance.exports[e.name] === 'function') {
      exports[e.name] = instance.exports[e.name];
    }
  }
  return exports;
}

/** Run a standalone wasm32 product (raw wasm, no dylink
 *  envelope) without a process, on the standalone run path's
 *  import layers (WASI, the libtcc1 unit's exports when
 *  options.libtcc1 supplies the unit, the default libc
 *  shims). The entry convention is the process's standalone
 *  runner's: _start when exported, else main(0, 0) — a
 *  standalone main has no argv area. This is the run a
 *  runnable JS product carrying the standalone runtime
 *  performs (see product-entry-light.mjs): Tinyc
 *  .exportRunnableJs composes that form only for products
 *  that declare no side modules and import nothing only the
 *  process machinery serves. options: { args, env, stdin,
 *  io, libtcc1 } — io is a text IO partial (default: the
 *  console IO), libtcc1 a libtcc1 unit file's text or bytes.
 *  Returns the exit code. */
function runStandaloneProduct(bytes, options = {}) {
  const io = options.io ? normalizeIO(options.io) : null;
  const module = bytes instanceof WebAssembly.Module
    ? bytes : new WebAssembly.Module(bytes);
  const names = new Set(
    WebAssembly.Module.exports(module).map((e) => e.name));
  let entry;
  let callArgs;
  if (!names.has('_start')) {
    if (!names.has('main')) {
      throw new TinycError(
        'tinyc: standalone main module exports neither _start nor main');
    }
    entry = 'main';
    callArgs = [0, 0];
  }
  const result = runWasmModuleSync(module, {
    args: options.args,
    env: options.env,
    stdin: options.stdin,
    io: io ? textIOToByteIO(io) : undefined,
    _libtcc1: options.libtcc1 != null
      ? libtcc1ExportsFromUnit(options.libtcc1) ?? undefined
      : undefined,
    entry,
    callArgs,
  });
  if (io) flushIO(io);
  if (typeof result === 'number') return result;
  return result?.exitCode ?? 0;
}

/** Where run paths put the compiled product in the virtual FS when
 *  no output path is given: TCC's own default output name, at the
 *  virtual FS root. */
export const DEFAULT_RUN_OUTPUT = '/a.out';

// Adapt an instance text IO ({ out, err } receiving strings) to the
// byte IO runWasmModule expects, decoding each fd_write chunk.
function textIOToByteIO(io) {
  const outDec = new TextDecoder();
  const errDec = new TextDecoder();
  return {
    out: (chunk) => io.out(outDec.decode(chunk, { stream: true })),
    err: (chunk) => io.err(errDec.decode(chunk, { stream: true })),
  };
}

// ---------------------------------------------------------------------
// Module memory helpers
//
// Passing strings/bytes into a module instance: if the module
// exports malloc (and free), writeModuleData allocates through it
// and the returned free() releases the block. Otherwise the caller
// supplies the write address with options.offset — a number, or a
// function (byteLength) => address for bump-allocator style layouts.
// ---------------------------------------------------------------------

function writeModuleData(instance, data, options = {}) {
  const memory = instance.exports.memory;
  if (!memory) throw new TinycError('tinyc: writeModuleData: module exports no memory');
  const chunk = typeof data === 'string' ? textEncoder.encode(data) : data;
  const malloc = instance.exports.malloc ?? instance.exports._malloc;
  let ptr;
  let free = null;
  if (typeof malloc === 'function' && options.offset === undefined) {
    ptr = malloc(chunk.length);
    if (!ptr && chunk.length > 0) throw new TinycError('tinyc: writeModuleData: malloc returned null');
    const freeFn = instance.exports.free ?? instance.exports._free;
    if (typeof freeFn === 'function') free = () => freeFn(ptr);
  } else if (options.offset !== undefined) {
    ptr = typeof options.offset === 'function' ? options.offset(chunk.length) : options.offset;
  } else {
    throw new TinycError(
      'tinyc: writeModuleData needs an exported malloc or options.offset'
    );
  }
  new Uint8Array(memory.buffer).set(chunk, ptr);
  return { ptr, length: chunk.length, free };
}

function readModuleData(instance, ptr, length) {
  const memory = instance.exports.memory;
  if (!memory) throw new TinycError('tinyc: readModuleData: module exports no memory');
  return new Uint8Array(memory.buffer).slice(ptr, ptr + length);
}

function readModuleCString(instance, ptr, maxLength = 1 << 16) {
  const memory = instance.exports.memory;
  if (!memory) throw new TinycError('tinyc: readModuleCString: module exports no memory');
  const m = new Uint8Array(memory.buffer);
  let end = ptr;
  while (end < m.length && end - ptr < maxLength && m[end] !== 0) end++;
  return textDecoder.decode(m.subarray(ptr, end));
}

// ---------------------------------------------------------------------
// Fine-grained API: one TCCState wrapped as a JS object.
// Method names mirror the libtcc functions they call. A method whose
// export is absent from the native module throws
// TinycMissingExportError naming that export.
// ---------------------------------------------------------------------

export const TCC_OUTPUT = {
  MEMORY: 1,
  EXE: 2,
  OBJ: 3,
  DLL: 4,
  PREPROCESS: 5,
};

// ---------------------------------------------------------------------
// Option strings (TinycState.setOptions)
//
// The native tcc_set_options splits its argument with the grammar
// splitOptionString implements — whitespace separates, double
// quotes group and are removed, a backslash escapes a following
// '"' or '\\' — and feeds the tokens to the TCC option parser.
// Two classes of those tokens cannot take effect that way in a
// libtcc state, and fail silently: an -l name is queued as a
// deferred input file, a queue only the command-line driver ever
// consumes; and the path arguments of -I / -isystem / -L / -B
// reach the native module unrelocated, so with the OPFS backend
// mounted they name directories nothing is mirrored to.
// setOptions therefore routes every option that has a dedicated
// state method through that method (which relocates the paths and
// keeps the state's own bookkeeping) and forwards the rest to
// tcc_set_options unchanged. Options that cannot take effect
// through a state at all — an input file, -o, -E, -r, the '--'
// separator — throw, naming the surface that does the job.
// ---------------------------------------------------------------------

/** Split an option string into tokens with the native splitter's
 *  grammar (see above). An unterminated double quote throws: the
 *  native splitter would silently run the quote to the end of the
 *  string and hand the parser different tokens than were written. */
function splitOptionString(str) {
  const tokens = [];
  let cur = null;
  let quoted = false;
  for (let i = 0; i < str.length; i++) {
    const c = str[i];
    if (cur === null) {
      if (c <= ' ') continue;
      cur = '';
    }
    if (c === '\\' && (str[i + 1] === '"' || str[i + 1] === '\\')) {
      cur += str[++i];
      continue;
    }
    if (c === '"') { quoted = !quoted; continue; }
    if (!quoted && c <= ' ') {
      tokens.push(cur);
      cur = null;
      continue;
    }
    cur += c;
  }
  if (quoted) {
    throw new TinycError(
      `tinyc: setOptions: unterminated double quote in ${JSON.stringify(str)}`);
  }
  if (cur !== null) tokens.push(cur);
  return tokens;
}

/** Re-join tokens into one option string for tcc_set_options so
 *  the native splitter reproduces exactly these tokens: every
 *  backslash and double quote is escaped, and a token containing
 *  whitespace or a double quote is wrapped in double quotes. */
function joinOptionTokens(tokens) {
  return tokens.map((tok) => {
    const esc = tok.replace(/\\/g, '\\\\').replace(/"/g, '\\"');
    return /[\s"]/.test(tok) ? `"${esc}"` : esc;
  }).join(' ');
}

/** Options setOptions forwards to tcc_set_options that take their
 *  argument as the following token (the native table's HAS_ARG
 *  entries without NOSEP, other than the routed and rejected
 *  ones). The pair is forwarded together so the value token is
 *  never reclassified as an option in its own right. */
const FORWARDED_VALUE_OPTIONS = new Set([
  '-soname', '-rstdin', '-include', '-MF', '-x', '-march',
  '-mfloat-abi', '-arch', '--param',
  '-compatibility_version', '-current_version', '-install_name',
  '-undefined',
]);

/** The stdio file backing for a run made through an instance:
 *  guest fopen reads and writes land in the instance's virtual FS
 *  — the same files the host stages with addFile and reads back
 *  with exportFile. A run with no instance behind it gets the shim
 *  layer's private in-memory file space instead (createDefaultShims
 *  with no fileSystem). */
function instanceFileSystem(tinyc) {
  return {
    read: (p) => {
      try {
        return tinyc.fs.hasFile(p) ? tinyc.fs.readFile(p) : null;
      } catch {
        return null;
      }
    },
    write: (p, bytes) => { tinyc.fs.addFileSync(p, bytes); },
    remove: (p) => tinyc.fs.removeFile(p),
    list: (p) => {
      try {
        // The store contract is a directory listing: the file
        // paths strictly under p. listFiles is a raw prefix
        // scan — the trailing slash is normalized away, so a
        // file path lists the file itself and a directory
        // prefix also lists siblings that merely share it.
        // Narrow its result to the slash-terminated prefix,
        // the semantics createMemoryFileSystem implements
        // directly for the same contract.
        const prefix = p === '/' ? '/' : p + '/';
        return tinyc.fs.listFiles(prefix)
          .filter((f) => f.startsWith(prefix));
      } catch {
        return null;
      }
    },
  };
}

/** The private in-memory file store of a process with no
 *  instance behind it: one Map behind the stdio backing
 *  contract (read/write/remove/list), held by the process so
 *  every shim set and thread worker of the process shares it. */
function createMemoryFileSystem() {
  const files = new Map();
  return {
    read: (p) => (files.has(p) ? files.get(p) : null),
    write: (p, bytes) => { files.set(p, bytes.slice()); },
    remove: (p) => files.delete(p),
    list: (p) => {
      const prefix = p === '/' ? '/' : p + '/';
      return [...files.keys()].filter((k) => k.startsWith(prefix));
    },
  };
}

// ---------------------------------------------------------------------
// URL add surfaces
//
// The state's add surfaces accept http:// and https:// URLs
// anywhere a path or a file is accepted, with the same semantics
// as the native compiler: a URL in a path list names a remote
// directory (its local mirror inside the virtual FS, under
// /url/<sha256 of the URL>, takes its place in the path list), a
// URL as a file names one remote file, and a fetched resource is
// either a single file or a zip package, decided by its content
// bytes (the PK\003\004 signature), never by its name. A zip
// package is unpacked and its contents take part by form: sources
// compile in package order, headers and libraries resolve through
// the package directory, and a package whose payload is a program
// stages that program for run().
//
// Compilation itself never waits on the network: the synchronous
// methods reject URLs, naming the asynchronous ones, and the
// asynchronous ones fetch the include closure (and library names)
// into the virtual FS first - the VFS copy is the cache, so a
// resource already materialized is not fetched again. Fetched
// content stays in the virtual FS (and its persistent store), so
// states created later, and run()'s replay, see it without any
// further fetching.
// ---------------------------------------------------------------------

function isHttpUrl(s) {
  return typeof s === 'string' &&
    (s.startsWith('http://') || s.startsWith('https://'));
}

function urlBasename(url) {
  const slash = url.lastIndexOf('/');
  return slash >= 0 ? url.slice(slash + 1) : url;
}

function urlParent(url) {
  const slash = url.lastIndexOf('/');
  return slash > 0 ? url.slice(0, slash) : url;
}

function urlJoin(dirUrl, name) {
  return dirUrl.endsWith('/') ? dirUrl + name : `${dirUrl}/${name}`;
}

function isZipBytes(bytes) {
  return bytes.length >= 4 &&
    bytes[0] === 0x50 && bytes[1] === 0x4b && bytes[2] === 3 && bytes[3] === 4;
}

function isSourceName(name) {
  return name.endsWith('.c') || name.endsWith('.S') || name.endsWith('.s');
}

function isBinaryUnitName(name) {
  return name.endsWith('.o') || name.endsWith('.a') || name.endsWith('.so') ||
    name.endsWith('.dll') || name.endsWith('.dylib') || name.endsWith('.def');
}

/** The file names tcc_add_library tries for a -l name, per target
 *  family - the same table as the native implementation. */
function libraryFileNames(name, target) {
  if (name.startsWith(':')) return [name.slice(1)];
  const t = String(target ?? '');
  if (t.includes('mingw')) {
    return [`${name}.def`, `lib${name}.def`, `${name}.dll`,
      `lib${name}.dll`, `lib${name}.a`];
  }
  if (t.includes('darwin')) {
    return [`lib${name}.dylib`, `lib${name}.tbd`, `lib${name}.a`];
  }
  return [`lib${name}.so`, `lib${name}.a`];
}

/** True when the bytes are a runnable program: an ELF object with
 *  a PT_INTERP segment and no DT_SONAME, or a PE image without the
 *  DLL characteristic. The same sniff as the native side. */
function fileBytesAreExec(bytes) {
  if (bytes.length >= 64 && bytes[0] === 0x7f && bytes[1] === 0x45 &&
      bytes[2] === 0x4c && bytes[3] === 0x46) {
    const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const is64 = bytes[4] === 2;
    if (bytes[5] !== 1) return false; // little-endian only
    const phoff = is64 ? Number(dv.getBigUint64(32, true)) : dv.getUint32(28, true);
    const phentsize = dv.getUint16(is64 ? 54 : 42, true);
    const phnum = dv.getUint16(is64 ? 56 : 44, true);
    let hasInterp = false;
    let dynOff = 0;
    for (let i = 0; i < phnum; i++) {
      const off = phoff + i * phentsize;
      if (off + 4 > bytes.length) break;
      const type = dv.getUint32(off, true);
      if (type === 3) hasInterp = true;
      if (type === 2) dynOff = is64 ? Number(dv.getBigUint64(off + 8, true)) : dv.getUint32(off + 4, true);
    }
    if (!hasInterp) return false;
    if (dynOff) {
      let p = dynOff;
      for (;;) {
        if (p + (is64 ? 16 : 8) > bytes.length) break;
        const tag = is64 ? Number(dv.getBigInt64(p, true)) : dv.getInt32(p, true);
        if (tag === 0) break;
        if (tag === 14) return false; // DT_SONAME: a library
        p += is64 ? 16 : 8;
      }
    }
    return true;
  }
  if (bytes.length >= 64 && bytes[0] === 0x4d && bytes[1] === 0x5a) {
    const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const peoff = dv.getUint32(0x3c, true);
    if (peoff + 24 <= bytes.length &&
        bytes[peoff] === 0x50 && bytes[peoff + 1] === 0x45 &&
        bytes[peoff + 2] === 0 && bytes[peoff + 3] === 0) {
      const chars = dv.getUint16(peoff + 4 + 18, true);
      return (chars & 0x2000) === 0;
    }
  }
  return false;
}

/** True when the bytes are a program in any of the forms a
 *  package can carry: an ELF/PE program (fileBytesAreExec), a
 *  standalone wasm module (exports its own memory and a main or
 *  _start entry, imports no memory), or a dylink main-module unit
 *  (flavor 1). */
function fileBytesAreProgram(bytes) {
  if (fileBytesAreExec(bytes)) return true;
  if (bytes.length >= 8 && bytes[0] === 0 && bytes[1] === 0x61 &&
      bytes[2] === 0x73 && bytes[3] === 0x6d &&
      typeof WebAssembly !== 'undefined') {
    try {
      const mod = new WebAssembly.Module(bytes);
      const exports = new Set(
        WebAssembly.Module.exports(mod).map((e) => e.name));
      const importsMemory = WebAssembly.Module.imports(mod)
        .some((i) => i.kind === 'memory');
      return !importsMemory && exports.has('memory') &&
        (exports.has('main') || exports.has('_start'));
    } catch {
      return false;
    }
  }
  if (isDylinkUnit(bytes)) {
    try {
      return libraryFromBytes('/probe', bytes).meta.flavor === 1;
    } catch {
      return false;
    }
  }
  return false;
}

// --- raw deflate (RFC 1951), the inflate the zip reader uses ----

function makeBitReader(bytes) {
  return { bytes, pos: 0, bitbuf: 0, bitcnt: 0 };
}

function inflateBits(b, need) {
  let val = b.bitbuf;
  while (b.bitcnt < need) {
    if (b.pos >= b.bytes.length) throw new TinycError('tinyc: corrupt deflate stream');
    val |= b.bytes[b.pos++] << b.bitcnt;
    b.bitcnt += 8;
  }
  b.bitbuf = val >> need;
  b.bitcnt -= need;
  return val & ((1 << need) - 1);
}

function buildHuffman(lengths) {
  const counts = new Array(16).fill(0);
  for (const l of lengths) {
    if (l > 15) throw new TinycError('tinyc: corrupt deflate stream');
    counts[l]++;
  }
  const symbols = [];
  if (counts[0] === lengths.length) return { counts, symbols };
  let left = 1;
  for (let len = 1; len < 16; len++) {
    left = (left << 1) - counts[len];
    if (left < 0) throw new TinycError('tinyc: corrupt deflate stream');
  }
  const offs = new Array(16).fill(0);
  for (let len = 1; len < 15; len++) offs[len + 1] = offs[len] + counts[len];
  lengths.forEach((l, i) => { if (l) symbols[offs[l]++] = i; });
  return { counts, symbols };
}

function huffmanDecode(b, h) {
  let code = 0, first = 0, index = 0;
  for (let len = 1; len < 16; len++) {
    code |= inflateBits(b, 1);
    const count = h.counts[len];
    if (code - count < first) return h.symbols[index + (code - first)];
    index += count;
    first = (first + count) << 1;
    code <<= 1;
  }
  throw new TinycError('tinyc: corrupt deflate stream');
}

const INFLATE_LEN_BASE = [3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27,
  31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258];
const INFLATE_LEN_EXTRA = [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3,
  3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0];
const INFLATE_DIST_BASE = [1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97,
  129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193,
  12289, 16385, 24577];
const INFLATE_DIST_EXTRA = [0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7,
  7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13];

function inflateRaw(data, expectedSize) {
  const b = makeBitReader(data);
  const out = new Uint8Array(expectedSize);
  let outLen = 0;
  for (;;) {
    const last = inflateBits(b, 1);
    const type = inflateBits(b, 2);
    if (type === 0) {
      b.bitbuf = 0; b.bitcnt = 0;
      if (b.pos + 4 > data.length) throw new TinycError('tinyc: corrupt deflate stream');
      const len = data[b.pos] | (data[b.pos + 1] << 8);
      const nlen = data[b.pos + 2] | (data[b.pos + 3] << 8);
      if (len !== (nlen ^ 0xffff)) throw new TinycError('tinyc: corrupt deflate stream');
      b.pos += 4;
      if (b.pos + len > data.length || outLen + len > expectedSize) {
        throw new TinycError('tinyc: corrupt deflate stream');
      }
      out.set(data.subarray(b.pos, b.pos + len), outLen);
      outLen += len;
      b.pos += len;
    } else if (type === 1 || type === 2) {
      let lit, dist;
      if (type === 1) {
        const lengths = new Array(288);
        for (let i = 0; i < 144; i++) lengths[i] = 8;
        for (let i = 144; i < 256; i++) lengths[i] = 9;
        for (let i = 256; i < 280; i++) lengths[i] = 7;
        for (let i = 280; i < 288; i++) lengths[i] = 8;
        lit = buildHuffman(lengths);
        dist = buildHuffman(new Array(32).fill(5));
      } else {
        const ORDER = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15];
        const hlit = inflateBits(b, 5) + 257;
        const hdist = inflateBits(b, 5) + 1;
        const hclen = inflateBits(b, 4) + 4;
        if (hlit > 288 || hdist > 32) throw new TinycError('tinyc: corrupt deflate stream');
        const lengths = new Array(288 + 32).fill(0);
        for (let i = 0; i < hclen; i++) lengths[ORDER[i]] = inflateBits(b, 3);
        const code = buildHuffman(lengths.slice(0, 19));
        const n = hlit + hdist;
        let i = 0;
        while (i < n) {
          const sym = huffmanDecode(b, code);
          if (sym < 16) {
            lengths[i++] = sym;
          } else if (sym === 16) {
            if (i === 0) throw new TinycError('tinyc: corrupt deflate stream');
            let rep = 3 + inflateBits(b, 2);
            if (i + rep > n) throw new TinycError('tinyc: corrupt deflate stream');
            while (rep-- > 0) { lengths[i] = lengths[i - 1]; i++; }
          } else if (sym === 17) {
            let rep = 3 + inflateBits(b, 3);
            if (i + rep > n) throw new TinycError('tinyc: corrupt deflate stream');
            while (rep-- > 0) lengths[i++] = 0;
          } else {
            let rep = 11 + inflateBits(b, 7);
            if (i + rep > n) throw new TinycError('tinyc: corrupt deflate stream');
            while (rep-- > 0) lengths[i++] = 0;
          }
        }
        lit = buildHuffman(lengths.slice(0, hlit));
        dist = buildHuffman(lengths.slice(hlit, hlit + hdist));
      }
      for (;;) {
        const sym = huffmanDecode(b, lit);
        if (sym < 256) {
          if (outLen >= expectedSize) throw new TinycError('tinyc: corrupt deflate stream');
          out[outLen++] = sym;
        } else if (sym === 256) {
          break;
        } else {
          const li = sym - 257;
          if (li >= 29) throw new TinycError('tinyc: corrupt deflate stream');
          let len = INFLATE_LEN_BASE[li];
          if (INFLATE_LEN_EXTRA[li]) len += inflateBits(b, INFLATE_LEN_EXTRA[li]);
          const dsym = huffmanDecode(b, dist);
          if (dsym >= 30) throw new TinycError('tinyc: corrupt deflate stream');
          let d = INFLATE_DIST_BASE[dsym];
          if (INFLATE_DIST_EXTRA[dsym]) d += inflateBits(b, INFLATE_DIST_EXTRA[dsym]);
          if (d > outLen || outLen + len > expectedSize) {
            throw new TinycError('tinyc: corrupt deflate stream');
          }
          while (len-- > 0) { out[outLen] = out[outLen - d]; outLen++; }
        }
      }
    } else {
      throw new TinycError('tinyc: corrupt deflate stream');
    }
    if (last) break;
  }
  if (outLen !== expectedSize) throw new TinycError('tinyc: corrupt zip package');
  return out;
}

// --- zip reading --------------------------------------------------

function zipEntryNameSafe(name) {
  if (name.startsWith('/') || name.startsWith('\\')) return false;
  return !name.split('/').some((seg) => seg === '..');
}

/** Unpack a zip package held in memory. Returns the entries -
 *  {name, bytes} - in package (central directory) order,
 *  directories excluded. Entry names that are absolute or climb
 *  out of the package fail the whole unpack, as natively. */
function unzipEntries(bytes) {
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let eocd = -1;
  const minPos = Math.max(0, bytes.length - 65557);
  for (let i = bytes.length - 22; i >= minPos; i--) {
    if (bytes[i] === 0x50 && bytes[i + 1] === 0x4b &&
        bytes[i + 2] === 5 && bytes[i + 3] === 6) { eocd = i; break; }
  }
  if (eocd < 0) throw new TinycError('tinyc: not a zip package');
  const count = dv.getUint16(eocd + 10, true);
  let pos = dv.getUint32(eocd + 16, true);
  const entries = [];
  for (let i = 0; i < count; i++) {
    if (pos + 46 > bytes.length || dv.getUint32(pos, true) !== 0x02014b50) {
      throw new TinycError('tinyc: corrupt zip package');
    }
    const method = dv.getUint16(pos + 10, true);
    const csize = dv.getUint32(pos + 20, true);
    const usize = dv.getUint32(pos + 24, true);
    const nlen = dv.getUint16(pos + 28, true);
    const elen = dv.getUint16(pos + 30, true);
    const clen = dv.getUint16(pos + 32, true);
    const lhoff = dv.getUint32(pos + 42, true);
    const name = textDecoder.decode(bytes.subarray(pos + 46, pos + 46 + nlen));
    pos += 46 + nlen + elen + clen;
    if (name.endsWith('/')) continue;
    if (!zipEntryNameSafe(name)) {
      throw new TinycError(`tinyc: zip entry '${name}' is not a safe relative path`);
    }
    if (lhoff + 30 > bytes.length || dv.getUint32(lhoff, true) !== 0x04034b50) {
      throw new TinycError('tinyc: corrupt zip package');
    }
    const dataOff = lhoff + 30 + dv.getUint16(lhoff + 26, true) +
      dv.getUint16(lhoff + 28, true);
    const data = bytes.subarray(dataOff, dataOff + csize);
    let content;
    if (method === 0) {
      if (csize !== usize) throw new TinycError('tinyc: corrupt zip package');
      content = new Uint8Array(data);
    } else if (method === 8) {
      content = inflateRaw(data, usize);
    } else {
      throw new TinycError(
        `tinyc: zip entry '${name}' uses an unsupported compression method`);
    }
    entries.push({ name, bytes: content });
  }
  return entries;
}

/** The #include / #include_next names a source text asks for, in
 *  order: {name, quoted}. Macro-computed names cannot be
 *  enumerated statically; those still fail at compile time exactly
 *  as before. */
function scanIncludeLines(text) {
  const out = [];
  for (const line of text.split('\n')) {
    const m = /^\s*#\s*include(?:_next)?\s*(?:"([^"]+)"|<([^>]+)>)/.exec(line);
    if (m) out.push({ name: m[1] ?? m[2], quoted: m[1] !== undefined });
  }
  return out;
}

/** Execute a compiled product's bytes on an instance: a dylink
 *  product runs as a threaded process's main module (a promise of
 *  the exit code); a standalone product runs synchronously through
 *  runWasmModuleSync, except one that imports the async transport
 *  shims, which runs through the JSPI standalone path and also
 *  returns a promise. This is the execution half of
 *  TinycState.run(), shared with the worker entry, which runs
 *  products handed over by a main-thread state in 'subprocess'
 *  mode. opts: { path, args, io (normalized), env, stdin, shims,
 *  imports, entry, callArgs, heapBase }. */
function executeProductBytes(instance, bytes, opts) {
  const io = opts.io;
  if (isDylinkUnit(bytes)) {
    // The run paths always create threaded processes
    // (threads design §2.1); runMainModule therefore returns
    // a promise, which run propagates.
    const proc = instance.createProcess({
      io,
      args: [opts.path, ...opts.args],
      env: opts.env,
      stdin: opts.stdin,
      shims: opts.shims,
      imports: opts.imports,
      threads: true,
    });
    return Promise.resolve(proc.runMainModule(bytes, {
      path: opts.path,
      entry: opts.entry,
      callArgs: opts.callArgs,
    })).then((result) => {
      flushIO(io);
      if (result && typeof result === 'object' && 'exitCode' in result) {
        return result.exitCode;
      }
      return result;
    });
  }
  // A standalone product has no _start: the entry is
  // opts.entry when given, else _start, else main(0, 0)
  // when the module exports main — the same entry
  // convention the process layer's standalone runner
  // applies (_runStandaloneModule). A standalone main has
  // no argv area, so it is called as main(0, 0); a module
  // exporting neither _start nor main keeps the no-_start
  // error from runWasmInstance.
  let entry = opts.entry;
  let callArgs = opts.callArgs;
  let module = bytes;
  if (entry === undefined) {
    module = new WebAssembly.Module(bytes);
    const names = new Set(WebAssembly.Module.exports(module).map((e) => e.name));
    if (!names.has('_start') && names.has('main')) {
      entry = 'main';
      callArgs = [0, 0];
    }
  }
  const runOptions = {
    args: [opts.path, ...opts.args],
    entry,
    callArgs,
    env: opts.env,
    imports: opts.imports,
    shims: opts.shims,
    stdin: opts.stdin,
    heapBase: opts.heapBase,
    fileSystem: instanceFileSystem(instance),
    _instanceShims: instance._shims,
    _libtcc1: instance._libtcc1Exports,
    io: textIOToByteIO(io),
  };
  // A standalone product that imports the async transport shims
  // (a guest that links a default library statically calls them
  // directly) cannot run on the synchronous path: the shims'
  // promises would be dropped and their return values read as 0.
  // Where the context has JSPI it runs through runWasmModule's
  // JSPI standalone path instead, and this function returns a
  // promise for the same result shape.
  const wasmModule = module instanceof WebAssembly.Module
    ? module : new WebAssembly.Module(module);
  const usesAsyncShims = WebAssembly.Module.imports(wasmModule)
    .some((imp) => imp.module === 'env' && XPORT_ASYNC_SHIMS.has(imp.name));
  if (usesAsyncShims && jspiAvailable()) {
    return Promise.resolve(runWasmModule(wasmModule, runOptions))
      .then((result) => {
        flushIO(io);
        if (result && typeof result === 'object' && 'exitCode' in result) {
          return result.exitCode;
        }
        return result;
      });
  }
  const result = runWasmModuleSync(wasmModule, runOptions);
  flushIO(io);
  if (result && typeof result === 'object' && 'exitCode' in result) {
    return result.exitCode;
  }
  return result;
}

export class TinycState {
  constructor(instance, handle) {
    this._instance = instance;
    this._bridge = instance._bridge;
    this.handle = handle;
    this._io = null;
    this._deleted = false;
    this._outputTypeSet = false;
    // Compilation operations recorded for run()'s replay (see
    // _record): only successful operations, and only once
    // createState has finished its own setup.
    this._ops = [];
    this._recording = false;
    // URL add surfaces (see the URL section above): the path
    // lists are tracked so the asynchronous entry points can
    // resolve and prefetch against the same lists the native
    // state searches; the URL registries map mirrors back to
    // their URLs.
    this._includePaths = [];
    this._sysincludePaths = [];
    this._libraryPaths = [];
    this._urlIncludeDirs = [];
    this._urlLibraryDirs = [];
    this._urlOrigins = new Map();
    this._urlAttempted = new Set();
    this._urlStagedExec = null;
    // Library names given through setOptions' -l: applied when
    // the state next forms a product (see _flushPendingLibraries),
    // not when the option is parsed.
    this._pendingLibraries = [];
  }

  /** Record a compilation operation for run()'s replay. run()
   *  re-compiles on a fresh state with the dylink flavor set
   *  before compiling, because the flavor is a
   *  code-generation-time property the original state (compiled
   *  standalone) cannot gain afterwards. Only successful
   *  operations are recorded; createState's own setup (-nostdlib,
   *  include directories) is not, because createState redoes it
   *  on the replay state. */
  _record(op) {
    if (this._recording) this._ops.push(op);
  }

  /** Replay one recorded operation on this state. A recorded
   *  options value never carries an output-form option (-c /
   *  -shared): setOptions applies those to the state it is
   *  called on and leaves them out of the recording, because
   *  the product form is run()'s to control through the output
   *  type, and a form recorded for a different product must not
   *  override it. */
  _replayOp(op) {
    switch (op.kind) {
      case 'options': this.setOptions(op.value); break;
      case 'includePath': this.addIncludePath(op.value); break;
      case 'sysincludePath': this.addSysincludePath(op.value); break;
      case 'libraryPath': this.addLibraryPath(op.value); break;
      case 'library': this.addLibrary(op.value); break;
      case 'libPath': this.setLibPath(op.value); break;
      case 'define': this.defineSymbol(op.sym, op.value); break;
      case 'undefine': this.undefineSymbol(op.sym); break;
      case 'addFile': this.addFile(op.value); break;
      case 'compileString': this.compileString(op.value); break;
      case 'compileFile': this.compileFile(op.value); break;
      default:
        throw new TinycError(`tinyc: unknown recorded operation ${op.kind}`);
    }
  }

  _call(name, returnType, argTypes, args) {
    if (this._deleted) throw new TinycError('tinyc: state already deleted');
    // The handle goes in as the first argument AND as a leading
    // 'number' in argTypes: the bridge converts args[i] through
    // argTypes[i], so prepending the handle to the values alone
    // shifts every converter one slot left (a 'string' converter
    // lands on the numeric handle, and the real string argument
    // reaches the module unconverted, as 0).
    return this._bridge.call(name, returnType,
      ['number', ...argTypes], [this.handle, ...args]);
  }

  _checkRc(name, rc) {
    if (typeof rc === 'number' && rc < 0) {
      throw new TinycError(`tinyc: ${name} failed with code ${rc}`, rc);
    }
    return rc;
  }

  /** Per-state IO. The error channel takes effect immediately through
   *  tcc_set_error_func; out/in are kept for JS-side helpers because
   *  native stdout routing is per-module (see Tinyc.setIO). */
  setIO(partial) {
    this._io = normalizeIO(partial, this._io ?? this._instance.io);
    this._installErrorFunc();
    return this;
  }

  get io() {
    return this._io ?? this._instance.io;
  }

  _installErrorFunc() {
    if (!this._bridge.has('tcc_set_error_func')) return;
    const io = this.io;
    const errorFunc = (opaque, msg) => {
      io.err(String(msg) + '\n');
    };
    this._errorFunc = errorFunc; // pinned: must outlive the state
    if (this._bridge.mode === 'mock') {
      this._bridge.native.tcc_set_error_func(this.handle, null, errorFunc);
    } else if (this._bridge.mode === 'emscripten') {
      const n = this._bridge.native;
      if (typeof n.addFunction === 'function') {
        const ptr = n.addFunction((opaque, msgPtr) => {
          errorFunc(opaque, n.UTF8ToString(msgPtr));
        }, 'vii');
        this._errorFuncPtr = ptr;
        n.ccall('tcc_set_error_func', null, ['number', 'number', 'number'],
          [this.handle, 0, ptr]);
      }
    }
    // raw mode: function-pointer upcalls need a wasm table slot; the
    // native default error writer already routes through module IO.
  }

  setLibPath(path) {
    this._call('tcc_set_lib_path', null, ['string'], [this._bridge.modulePath(path)]);
    this._record({ kind: 'libPath', value: path });
    return this;
  }

  /** Set compiler options from one string, with the command-line
   *  spellings a C programmer expects: setOptions('-I/inc -L/lib
   *  -lfoo -DNAME=1'). Every option that has a dedicated state
   *  method is routed through it — -I -> addIncludePath, -isystem
   *  -> addSysincludePath, -L -> addLibraryPath, -B -> setLibPath,
   *  -D -> defineSymbol, -U -> undefineSymbol — in the joined
   *  ("-I/inc") and separate ("-I", "/inc") forms alike, so paths
   *  are relocated into the module filesystem like the methods'
   *  own arguments. The output-form options -c and -shared select
   *  the state's output type (TCC_OUTPUT.OBJ / .DLL) on this state;
   *  they are not part of the recorded operation, because run()
   *  forms its product with its own output type on the replay
   *  state. An -l name is queued and added when the state next
   *  forms a product (outputFile / relocate, and run() through
   *  its replay's outputFile): a library is pulled for the symbols
   *  undefined at the moment it is added, and an options string is
   *  normally given before any compilation, when nothing is
   *  undefined yet. Every remaining option is forwarded to
   *  tcc_set_options as written. Options that cannot take effect
   *  through a state — an input file or @listfile, the '--'
   *  separator, -o (a state names its product in outputFile /
   *  run's outputPath), -E and -r (output forms a state does not
   *  have) — throw a TinycError naming the surface that does the
   *  job, instead of being silently dropped. */
  setOptions(str) {
    const tokens = splitOptionString(String(str));
    const kept = [];    // tokens re-applied when run() replays this op
    const routed = [];  // path/define applications, in token order
    const forms = [];   // output-form applications (-c / -shared)
    const libs = [];    // -l names for _pendingLibraries
    const forward = []; // tokens handed to tcc_set_options
    // The value of an option that takes an argument, in joined or
    // separate form exactly as the native parser accepts both;
    // records the consumed tokens as kept. Returns [value, next]
    // or null when tokens[i] is not this option.
    const argOf = (i, name) => {
      const tok = tokens[i];
      if (tok === name) {
        if (i + 1 >= tokens.length) {
          throw new TinycError(
            `tinyc: setOptions: option ${name} needs an argument`);
        }
        kept.push(tok, tokens[i + 1]);
        return [tokens[i + 1], i + 2];
      }
      if (tok.startsWith(name) && tok.length > name.length) {
        kept.push(tok);
        return [tok.slice(name.length), i + 1];
      }
      return null;
    };
    let i = 0;
    while (i < tokens.length) {
      const tok = tokens[i];
      let m;
      if ((m = argOf(i, '-I'))) {
        const [v, n] = m;
        routed.push(() => this.addIncludePath(v));
        i = n;
      } else if ((m = argOf(i, '-isystem'))) {
        const [v, n] = m;
        routed.push(() => this.addSysincludePath(v));
        i = n;
      } else if ((m = argOf(i, '-L'))) {
        const [v, n] = m;
        routed.push(() => this.addLibraryPath(v));
        i = n;
      } else if ((m = argOf(i, '-B'))) {
        const [v, n] = m;
        routed.push(() => this.setLibPath(v));
        i = n;
      } else if ((m = argOf(i, '-D'))) {
        const [v, n] = m;
        const eq = v.indexOf('=');
        if (eq < 0) routed.push(() => this.defineSymbol(v));
        else routed.push(() => this.defineSymbol(v.slice(0, eq), v.slice(eq + 1)));
        i = n;
      } else if ((m = argOf(i, '-U'))) {
        const [v, n] = m;
        routed.push(() => this.undefineSymbol(v));
        i = n;
      } else if ((m = argOf(i, '-l'))) {
        const [v, n] = m;
        libs.push(v);
        i = n;
      } else if (tok === '-c') {
        forms.push(() => this.setOutputType(TCC_OUTPUT.OBJ));
        i++;
      } else if (tok === '-shared') {
        forms.push(() => this.setOutputType(TCC_OUTPUT.DLL));
        i++;
      } else if (tok.startsWith('-o')) {
        throw new TinycError(
          'tinyc: setOptions: -o cannot take effect on a state; ' +
          'name the product in outputFile(path) or run(..., { outputPath })');
      } else if (tok === '-E' || tok === '-r') {
        throw new TinycError(
          `tinyc: setOptions: ${tok} selects an output form a state does not have; ` +
          'use callMain for the command-line output modes');
      } else if (tok === '--' || tok === '-' || !tok.startsWith('-')) {
        throw new TinycError(
          `tinyc: setOptions: ${JSON.stringify(tok)} is not an option; ` +
          'input files go through addFile / compileFile / compileString');
      } else if (FORWARDED_VALUE_OPTIONS.has(tok)) {
        // An option the native parser pairs with the following
        // token as its value: the pair is forwarded together, so
        // the value is never mistaken for an option of its own.
        if (i + 1 >= tokens.length) {
          throw new TinycError(
            `tinyc: setOptions: option ${tok} needs an argument`);
        }
        forward.push(tok, tokens[i + 1]);
        kept.push(tok, tokens[i + 1]);
        i += 2;
      } else {
        forward.push(tok);
        kept.push(tok);
        i++;
      }
    }
    // Classification is complete before anything is applied, so a
    // string that throws leaves the state untouched. The routed
    // applications call the state's own methods with recording
    // suppressed: this call records a single options operation,
    // whose value replays the whole string.
    let rc = 0;
    const wasRecording = this._recording;
    this._recording = false;
    try {
      for (const apply of routed) apply();
      if (forward.length) {
        rc = this._checkRc('tcc_set_options',
          this._call('tcc_set_options', 'number', ['string'],
            [joinOptionTokens(forward)]));
      }
      for (const apply of forms) apply();
    } finally {
      this._recording = wasRecording;
    }
    if (libs.length) this._pendingLibraries.push(...libs);
    if (kept.length) {
      this._record({ kind: 'options', value: joinOptionTokens(kept) });
    }
    return rc;
  }

  /** Add the libraries queued by setOptions' -l options. Called
   *  when the state forms a product (outputFile / relocate): only
   *  then are the program's undefined symbols known, and a library
   *  is pulled for exactly those. A name whose library is not
   *  found throws here, from addLibrary, and stays queued. */
  _flushPendingLibraries() {
    if (!this._pendingLibraries.length) return;
    const wasRecording = this._recording;
    this._recording = false;
    try {
      while (this._pendingLibraries.length) {
        this.addLibrary(this._pendingLibraries[0]);
        this._pendingLibraries.shift();
      }
    } finally {
      this._recording = wasRecording;
    }
  }

  addIncludePath(path) {
    if (isHttpUrl(path)) {
      throw new TinycError(
        `tinyc: addIncludePath: ${path} is a URL; use addIncludePathFromUrl() instead`);
    }
    const rc = this._checkRc('tcc_add_include_path',
      this._call('tcc_add_include_path', 'number', ['string'], [this._bridge.modulePath(path)]));
    this._includePaths.push(normalizeVfsPath(path));
    this._record({ kind: 'includePath', value: path });
    return rc;
  }

  addSysincludePath(path) {
    if (isHttpUrl(path)) {
      throw new TinycError(
        `tinyc: addSysincludePath: ${path} is a URL; use addSysincludePathFromUrl() instead`);
    }
    const rc = this._checkRc('tcc_add_sysinclude_path',
      this._call('tcc_add_sysinclude_path', 'number', ['string'], [this._bridge.modulePath(path)]));
    this._sysincludePaths.push(normalizeVfsPath(path));
    this._record({ kind: 'sysincludePath', value: path });
    return rc;
  }

  addLibraryPath(path) {
    if (isHttpUrl(path)) {
      throw new TinycError(
        `tinyc: addLibraryPath: ${path} is a URL; use addLibraryPathFromUrl() instead`);
    }
    const rc = this._checkRc('tcc_add_library_path',
      this._call('tcc_add_library_path', 'number', ['string'], [this._bridge.modulePath(path)]));
    this._libraryPaths.push(normalizeVfsPath(path));
    this._record({ kind: 'libraryPath', value: path });
    return rc;
  }

  addLibrary(name) {
    const rc = this._checkRc('tcc_add_library',
      this._call('tcc_add_library', 'number', ['string'], [name]));
    this._record({ kind: 'library', value: name });
    return rc;
  }

  defineSymbol(sym, value = '1') {
    this._call('tcc_define_symbol', null, ['string', 'string'], [sym, value]);
    this._record({ kind: 'define', sym, value });
    return this;
  }

  undefineSymbol(sym) {
    this._call('tcc_undefine_symbol', null, ['string'], [sym]);
    this._record({ kind: 'undefine', sym });
    return this;
  }

  setOutputType(type) {
    const rc = this._checkRc('tcc_set_output_type',
      this._call('tcc_set_output_type', 'number', ['number'], [type]));
    this._outputTypeSet = true;
    this._outputType = type;
    return rc;
  }

  /* tcc_set_output_type is not a plain setter in libtcc: it also
   * creates the state's ELF sections (tccelf_new), and upstream's
   * contract is that it MUST be called before any compilation —
   * compiling without it runs tccelf_end_file over sections that
   * do not exist and traps inside put_elf_sym. Establish the
   * MEMORY default lazily, exactly once, at the first compiling
   * entry point; an explicit setOutputType beforehand suppresses
   * the default, and tccelf_new is never run twice on one state. */
  _ensureOutputType() {
    if (!this._outputTypeSet) this.setOutputType(TCC_OUTPUT.MEMORY);
  }

  /** Add a file (source, object or archive) by virtual path. The file
   *  must exist in the instance's virtual FS; it is synced to the
   *  native filesystem first when an adapter is mounted. The path
   *  handed to tcc_add_file is the file's location inside the
   *  module FS (bridge.modulePath), which differs from the virtual
   *  path when the OPFS backend is mounted. */
  addFile(path) {
    if (isHttpUrl(path)) {
      throw new TinycError(
        `tinyc: addFile: ${path} is a URL; use addFileFromUrl() instead`);
    }
    const p = normalizeVfsPath(path);
    if (this._bridge.mode !== 'mock' && !this._instance.fs.hasFile(p)) {
      throw new TinycError(`tinyc: addFile: ${p} is not in the virtual FS`);
    }
    // A zip package (by content signature, never by name) is
    // unpacked and its contents added by form, exactly as the
    // native add surface treats it. The bytes must be readable
    // synchronously; a persisted package that is not in the
    // content cache falls through to the plain path below.
    if (this._bridge.mode !== 'mock') {
      let bytes = null;
      try { bytes = this._instance.fs.readFile(p); } catch { bytes = null; }
      if (bytes && isZipBytes(bytes)) {
        return this._addPackageFromBytes(bytes,
          `/url/${sha256Hex(bytes)}/pkg`);
      }
    }
    this._instance.fs.syncFile(p);
    this._ensureOutputType();
    const rc = this._checkRc('tcc_add_file',
      this._call('tcc_add_file', 'number', ['string'], [this._bridge.modulePath(p)]));
    this._record({ kind: 'addFile', value: p });
    return rc;
  }

  compileString(source) {
    this._ensureOutputType();
    const rc = this._checkRc('tcc_compile_string',
      this._call('tcc_compile_string', 'number', ['string'], [source]));
    this._record({ kind: 'compileString', value: source });
    return rc;
  }

  /** Compile a file from the virtual FS: its content is fed through
   *  tcc_compile_string with a #line marker carrying the path, so no
   *  native filesystem access is needed for plain sources. The
   *  marker carries the virtual path exactly as given — it is what
   *  diagnostics show the user — never the file's location inside
   *  the module FS. */
  compileFile(path) {
    if (isHttpUrl(path)) {
      throw new TinycError(
        `tinyc: compileFile: ${path} is a URL; use addFileFromUrl() to add it, ` +
        `or compileFileAsync() for a file already in the virtual FS`);
    }
    const p = normalizeVfsPath(path);
    const src = this._instance.fs.readTextFile(p);
    const marked = `#line 1 "${p}"\n${src}`;
    this._ensureOutputType();
    const rc = this._checkRc('tcc_compile_string',
      this._call('tcc_compile_string', 'number', ['string'], [marked]));
    this._record({ kind: 'compileFile', value: p });
    return rc;
  }

  // --- URL add surfaces (asynchronous) --------------------------

  /** Fetch one URL's bytes. A 404 is a soft miss (null) only with
   *  soft404; every other failure throws, as does a 404 without
   *  it. `fetchImpl` is injectable per call, as in
   *  VirtualFS.addFileFromUrl. */
  async _urlFetch(url, { fetchImpl = globalThis.fetch } = {},
                  { soft404 = false } = {}) {
    if (typeof fetchImpl !== 'function') {
      throw new TinycError('tinyc: URL support needs a fetch implementation');
    }
    const res = await fetchImpl(url);
    if (res && res.ok === false) {
      if (soft404 && res.status === 404) return null;
      throw new TinycError(`tinyc: fetching ${url} failed with status ${res.status}`);
    }
    return new Uint8Array(await res.arrayBuffer());
  }

  /** Fetch one name into a network-backed directory, at most once
   *  per (destination directory, URL) pair on this state. The
   *  attempted key names the destination directory as well as the
   *  URL, so an entry only ever suppresses the exact fetch it
   *  records: the same URL fetched into another directory (the
   *  directory of a file added by URL, an include mirror) is a
   *  different fetch and is not suppressed. */
  async _urlTryFetch(baseUrl, destDir, name, opts) {
    const full = urlJoin(baseUrl, name);
    const key = `${destDir}\n${full}`;
    if (this._urlAttempted.has(key)) return false;
    this._urlAttempted.add(key);
    const bytes = await this._urlFetch(full, opts, { soft404: true });
    if (!bytes) return false;
    await this._instance.fs.addFile(`${destDir}/${name}`, bytes);
    return true;
  }

  /** The URL a virtual directory mirrors, or null. */
  _urlDirUrl(dir) {
    for (const d of [...this._urlIncludeDirs, ...this._urlLibraryDirs]) {
      if (d.mirror === dir) return d.url;
    }
    return this._urlOrigins.get(dir) ?? null;
  }

  _registerUrlDir(list, url, kind) {
    if (!isHttpUrl(url)) {
      throw new TinycError(`tinyc: not an http(s) URL: ${url}`);
    }
    const mirror = `/url/${sha256Hex(textEncoder.encode(url))}`;
    if (!list.some((d) => d.url === url)) {
      list.push({ url, mirror });
      this._urlOrigins.set(mirror, url);
    }
    if (kind === 'include') this.addIncludePath(mirror);
    else if (kind === 'sysinclude') this.addSysincludePath(mirror);
    else this.addLibraryPath(mirror);
    return mirror;
  }

  /** Register a URL as an include directory: header names resolve
   *  underneath it. Nothing is fetched yet - the include closure
   *  is fetched by the compiling entry points (compileStringAsync,
   *  compileFileAsync, addFileFromUrl), into the directory's
   *  mirror in the virtual FS. Returns the mirror path. */
  async addIncludePathFromUrl(url, _opts = {}) {
    return this._registerUrlDir(this._urlIncludeDirs, url, 'include');
  }

  /** Register a URL as a system include directory; see
   *  addIncludePathFromUrl. */
  async addSysincludePathFromUrl(url, _opts = {}) {
    return this._registerUrlDir(this._urlIncludeDirs, url, 'sysinclude');
  }

  /** Register a URL as a library directory: -l names resolve
   *  underneath it through addLibraryAsync. Returns the mirror
   *  path. */
  async addLibraryPathFromUrl(url, _opts = {}) {
    return this._registerUrlDir(this._urlLibraryDirs, url, 'library');
  }

  /** Resolve one #include name the way the preprocessor will, in
   *  the preprocessor's own order, fetching from a network-backed
   *  directory when the name is missing there. A resolved or
   *  newly fetched path joins the scan queue. */
  async _urlResolveInclude(name, quoted, curDir, queue, opts) {
    const fs = this._instance.fs;
    if (name.startsWith('/')) {
      if (fs.hasFile(name)) queue.push(normalizeVfsPath(name));
      return;
    }
    if (quoted && curDir) {
      const p = normalizeVfsPath(`${curDir}/${name}`);
      if (fs.hasFile(p)) { queue.push(p); return; }
      const origin = this._urlOrigins.get(curDir);
      if (origin && await this._urlTryFetch(origin, curDir, name, opts)) {
        queue.push(p);
        return;
      }
    }
    for (const dir of [...this._includePaths, ...this._sysincludePaths]) {
      const p = normalizeVfsPath(`${dir}/${name}`);
      if (fs.hasFile(p)) { queue.push(p); return; }
      const base = this._urlDirUrl(dir);
      if (base && await this._urlTryFetch(base, dir, name, opts)) {
        queue.push(p);
        return;
      }
    }
  }

  /** Populate the network-backed directories with everything the
   *  given roots include, transitively, before compilation
   *  starts. Does nothing unless a URL was added to this state. */
  async _urlPrefetch(rootPaths, rootText, opts = {}) {
    if (this._urlIncludeDirs.length === 0 &&
        this._urlOrigins.size === 0) return;
    const fs = this._instance.fs;
    const queue = [];
    const scanned = new Set();
    const scan = async (text, curDir) => {
      for (const inc of scanIncludeLines(text)) {
        await this._urlResolveInclude(inc.name, inc.quoted, curDir, queue, opts);
      }
    };
    if (rootText != null) await scan(rootText, null);
    for (const p of rootPaths) queue.push(normalizeVfsPath(p));
    while (queue.length > 0 && scanned.size < 4096) {
      const path = queue.shift();
      if (scanned.has(path)) continue;
      scanned.add(path);
      let bytes;
      try {
        bytes = await fs.readFileAsync(path);
      } catch {
        continue;
      }
      const head = bytes.subarray(0, 8192);
      if (head.includes(0)) continue; // binary: no scannable includes
      await scan(textDecoder.decode(bytes), vfsDirname(path));
    }
  }

  /** Add a zip package's contents to the state by form, from its
   *  bytes. The package directory joins the include and library
   *  paths, so headers and libraries inside the package resolve
   *  by name. A package with sources compiles them in package
   *  order; a package without sources but with a program stages
   *  that program for run(); otherwise the package's archives
   *  and shared objects join as library units. A package whose
   *  entry list is already recorded in the virtual FS is reused
   *  without unpacking again. */
  _addPackageFromBytes(bytes, root) {
    const fs = this._instance.fs;
    const entriesFile = `${root}/.tinyc-pkg-entries`;
    let names;
    let staged = null;
    if (fs.hasFile(entriesFile)) {
      names = JSON.parse(fs.readTextFile(entriesFile));
    } else {
      staged = unzipEntries(bytes);
      names = staged.map((e) => e.name);
      for (const e of staged) fs.addFileSync(`${root}/${e.name}`, e.bytes);
      fs.addFileSync(entriesFile, JSON.stringify(names));
    }
    this.addIncludePath(root);
    this.addLibraryPath(root);
    const entryBytes = (name) => {
      const e = staged?.find((x) => x.name === name);
      return e ? e.bytes : fs.readFile(`${root}/${name}`);
    };
    const hasSrc = names.some(isSourceName);
    let rc = 0;
    if (hasSrc) {
      for (const name of names) {
        if (isSourceName(name) || isBinaryUnitName(name)) {
          rc = this.addFile(`${root}/${name}`);
        }
      }
      return rc;
    }
    const execName = names.find((name) => fileBytesAreProgram(entryBytes(name)));
    if (execName) {
      this._urlStagedExec = { path: `${root}/${execName}`, dir: root };
      return 0;
    }
    for (const name of names) {
      if (isBinaryUnitName(name)) rc = this.addFile(`${root}/${name}`);
    }
    return rc;
  }

  /** Fetch a file by URL and add it: a source file compiles (its
   *  include closure is fetched first, including quoted includes
   *  resolved against the directory the file was fetched from),
   *  an archive or object links, and a zip package - by content
   *  signature - is unpacked and added by form. A URL already
   *  materialized in the virtual FS is not fetched again. */
  async addFileFromUrl(url, opts = {}) {
    if (!isHttpUrl(url)) {
      throw new TinycError(`tinyc: addFileFromUrl: not an http(s) URL: ${url}`);
    }
    const fs = this._instance.fs;
    const hash = sha256Hex(textEncoder.encode(url));
    const filePath = `/url/${hash}/${urlBasename(url)}`;
    let bytes = fs.hasFile(filePath)
      ? await fs.readFileAsync(filePath)
      : null;
    if (!bytes) bytes = await this._urlFetch(url, opts);
    if (isZipBytes(bytes)) {
      return this._addPackageFromBytes(bytes, `/url/${hash}/pkg`);
    }
    if (!fs.hasFile(filePath)) await fs.addFile(filePath, bytes);
    const dir = vfsDirname(filePath);
    if (!this._urlOrigins.has(dir)) {
      this._urlOrigins.set(dir, urlParent(url));
    }
    if (isSourceName(filePath) || filePath.endsWith('.h')) {
      await this._urlPrefetch([filePath], null, opts);
    }
    return this.addFile(filePath);
  }

  /** Compile a source string, fetching its include closure from
   *  the registered URL directories first. */
  async compileStringAsync(source, opts = {}) {
    await this._urlPrefetch([], source, opts);
    return this.compileString(source);
  }

  /** Compile a file from the virtual FS, fetching its include
   *  closure from the registered URL directories first. */
  async compileFileAsync(path, opts = {}) {
    const p = normalizeVfsPath(path);
    await this._urlPrefetch([p], null, opts);
    return this.compileFile(p);
  }

  /** Add a library by -l name, fetching it from the registered
   *  URL library directories first (per directory, the same file
   *  forms and order the native lookup tries). Names already
   *  present locally are left to the native lookup untouched. */
  async addLibraryAsync(name, opts = {}) {
    const fs = this._instance.fs;
    const formats = libraryFileNames(name, this._instance.target);
    let satisfied = false;
    for (const dir of this._libraryPaths) {
      if (satisfied) break;
      for (const f of formats) {
        if (fs.hasFile(`${dir}/${f}`)) { satisfied = true; break; }
      }
      if (satisfied) break;
      const urlDir = this._urlLibraryDirs.find((d) => d.mirror === dir);
      if (urlDir) {
        for (const f of formats) {
          if (await this._urlTryFetch(urlDir.url, dir, f, opts)) {
            satisfied = true;
            // On the wasm target an import library is only the
            // link-time half of the library: its unit file (the
            // dylink envelope the process loads by name) belongs
            // to the same directory, so fetch its name forms too.
            if (f.endsWith('.a') &&
                String(this._instance.target ?? '').includes('wasm32') &&
                !name.startsWith(':')) {
              for (const form of libraryNameForms(`lib${name}`).slice(1)) {
                await this._urlTryFetch(urlDir.url, dir, form, opts);
              }
            }
            break;
          }
        }
      }
    }
    return this.addLibrary(name);
  }

  /** Write the compiled product to a virtual path. TCC writes it
   *  inside the module FS (at bridge.modulePath(path)); the
   *  product stays inside the instance from there — the run
   *  paths execute it in place, and Tinyc.exportRunnableJs
   *  composes it into the finished product file that leaves
   *  the package: the runnable JS bundle for a main product,
   *  the complete side module file for a library. */
  outputFile(path) {
    // The link uses exactly the libraries the state was given:
    // like the tcc command line, this API adds none of its own
    // (a program that uses math or dl functions names libm or
    // libdl through addLibrary, the way a command line names
    // -lm or -ldl). Adding libraries here would make a hosted
    // link through this package produce a different product
    // -- extra DT_NEEDED entries -- than the same compilation
    // through the native driver. The one queue flushed here is
    // the state's own: libraries named through setOptions' -l,
    // which are the state's given libraries in deferred form
    // (see _flushPendingLibraries).
    this._flushPendingLibraries();
    return this._checkRc('tcc_output_file',
      this._call('tcc_output_file', 'number', ['string'],
        [this._bridge.modulePath(normalizeVfsPath(path))]));
  }

  relocate() {
    this._flushPendingLibraries();
    return this._checkRc('tcc_relocate',
      this._call('tcc_relocate', 'number', [], []));
  }

  getSymbol(name) {
    return this._call('tcc_get_symbol', 'number', ['string'], [name]);
  }

  /** Run the compiled program. Only on the wasm32 target, and not
   *  through the native module: a WASM module cannot instantiate
   *  another module from inside itself, and native TCC provides no
   *  tcc_run for the wasm target. Instead the glue layer writes the
   *  product to a file in the virtual FS (options.outputPath,
   *  default DEFAULT_RUN_OUTPUT), reads its bytes back, and
   *  instantiates it in the host with runWasmModuleSync — the WASI
   *  argv is [outputPath, ...args]. Returns the program's exit code
   *  for a _start module, or the named entry's return value when
   *  options.entry is given. A standalone product that exports
   *  main but no _start runs main(0, 0) — it has no argv area —
   *  and main's return value is the exit code. On every other target the glue layer
   *  throws TinycRunNotSupportedError before anything is passed to
   *  the native module — those targets compile to files only.
   *  A standalone product shares the instance's virtual FS as its
   *  stdio file space, as the threaded process does for a dylink
   *  product: guest fopen reads files the host staged and guest
   *  writes come back through exportFile.
   *  options: { outputPath, entry, callArgs, env, imports, shims,
   *  stdin, heapBase, io } — entry/callArgs/env/imports/shims/stdin/
   *  heapBase forward to runWasmModuleSync (and entry/callArgs to
   *  the dylink process's runMainModule), and the instance's
   *  registered shims apply automatically; io is a text IO partial
   *  (default: this state's IO) whose out/err receive the program's
   *  fd_write output, decoded. A dylink product runs through a
   *  threaded process, so for it run returns a promise of the
   *  exit code or entry return value (threads design §2.3); a
   *  standalone product returns the value synchronously, unless
   *  it imports the async transport shims, in which case it runs
   *  through the JSPI standalone path and likewise returns a
   *  promise.
   *
   *  options.mode selects the execution mode, with the same two
   *  values as the native run interfaces: 'in-process' (the
   *  default) is the execution described above, in this JS
   *  context. 'subprocess' executes the same product bytes in a
   *  dedicated Worker (a fresh TinycWorker running this package's
   *  worker entry, terminated when the run ends) and returns a
   *  promise of a status object { kind: 'exited', exitCode }.
   *  The worker loads its own instance for this state's target
   *  with the default sysroot resolution, and the run's io is
   *  forwarded over the worker's io channel. A guest failure that
   *  kills the worker-side run (a WASM trap, an instantiation
   *  error) rejects the promise with that error: the browser has
   *  no signal to report, so there is no 'signaled' status here.
   *  Neither mode is a security sandbox. */
  run(args = [], options = {}) {
    const mode = options.mode ?? 'in-process';
    if (mode !== 'in-process' && mode !== 'subprocess') {
      throw new TinycError(
        `tinyc: unknown run mode: ${mode} (use 'in-process' or 'subprocess')`);
    }
    if (!isRunnableTarget(this._instance.target)) {
      throw new TinycRunNotSupportedError(this._instance.target);
    }
    // A staged binary package (see _addPackageFromBytes) is the
    // program to run when the state compiled nothing of its own:
    // the package's program runs from the virtual FS - directly
    // as a standalone module, or as a process's main module when
    // it is a dylink unit, whose named libraries then resolve
    // through the process like any other's.
    if (this._urlStagedExec &&
        !this._ops.some((op) => op.kind === 'addFile' ||
                                op.kind === 'compileString' ||
                                op.kind === 'compileFile')) {
      const staged = this._urlStagedExec;
      const bytes = this._instance._exportFileRaw(staged.path);
      if (isDylinkUnit(bytes)) {
        const io = normalizeIO(options.io, this.io);
        const proc = this._instance.createProcess({
          io,
          args: [staged.path, ...args.map(String)],
          env: options.env,
          stdin: options.stdin,
          shims: options.shims,
          imports: options.imports,
          threads: true,
        });
        return Promise.resolve(proc.runMainModule(bytes, {
          path: staged.path,
          entry: options.entry,
          callArgs: options.callArgs,
        })).then((result) => {
          flushIO(io);
          if (result && typeof result === 'object' && 'exitCode' in result) {
            return result.exitCode;
          }
          return result;
        });
      }
      // The same entry convention as the compiled standalone
      // path below: _start when exported, else main(0, 0) for a
      // module that exports main but no _start.
      let entry = options.entry;
      let callArgs = options.callArgs;
      if (entry === undefined) {
        const mod = new WebAssembly.Module(bytes);
        const names = new Set(
          WebAssembly.Module.exports(mod).map((e) => e.name));
        if (!names.has('_start') && names.has('main')) {
          entry = 'main';
          callArgs = [0, 0];
        }
      }
      return this._instance.runWasmFile(staged.path, {
        ...options,
        entry,
        callArgs,
        args: [staged.path, ...args.map(String)],
      });
    }
    const outputPath = options.outputPath ?? DEFAULT_RUN_OUTPUT;
    // The product is built as a dylink main module and run as a
    // process's main module (its exports enter the global symbol
    // table; it can dlopen further modules). A product that is
    // not a dylink unit file runs in its standalone form, as
    // before.
    // The dylink flavor follows the output type, and the output
    // type must be settled before compiling - so the recorded
    // operations are re-compiled on a fresh state with EXE
    // output type set first, whatever form the original state
    // was used for; the original state is untouched, so a later
    // outputFile on it still produces its own product.
    const replay = this._instance.createState();
    try {
      replay.setOutputType(TCC_OUTPUT.EXE);
      for (const op of this._ops) replay._replayOp(op);
      replay.outputFile(outputPath);
    } finally {
      replay.delete();
    }
    const bytes = this._instance._exportFileRaw(outputPath);
    const io = normalizeIO(options.io, this.io);
    if (mode === 'subprocess') {
      return this._runInWorker(bytes, outputPath, args, io, options);
    }
    return executeProductBytes(this._instance, bytes, {
      path: outputPath,
      args: args.map(String),
      io,
      env: options.env,
      stdin: options.stdin,
      shims: options.shims,
      imports: options.imports,
      entry: options.entry,
      callArgs: options.callArgs,
      heapBase: options.heapBase,
    });
  }

  /** Execute this state's product in a dedicated Worker (the
   *  'subprocess' run mode): a fresh TinycWorker runs the product
   *  bytes on its own instance and is terminated when the run
   *  settles. Resolves to { kind: 'exited', exitCode }. */
  async _runInWorker(bytes, outputPath, args, io, options) {
    const { TinycWorker } = await import('./worker.mjs');
    const worker = new TinycWorker({
      target: this._instance.target,
      io,
      workerUrl: options.workerUrl,
    });
    try {
      return await worker.runProduct(bytes, {
        args: args.map(String),
        path: outputPath,
      });
    } finally {
      worker.terminate();
    }
  }

  delete() {
    if (this._deleted) return;
    this._deleted = true;
    if (this._bridge.has('tcc_delete')) {
      this._bridge.call('tcc_delete', null, [], [this.handle]);
    }
    if (this._errorFuncPtr && typeof this._bridge.native.removeFunction === 'function') {
      this._bridge.native.removeFunction(this._errorFuncPtr);
      this._errorFuncPtr = null;
    }
    this._instance._forgetState(this);
  }

  [Symbol.dispose]() {
    this.delete();
  }
}

// Compiler options whose value is a filesystem path, in the
// separate form ("-o file") and in the joined form ("-I/dir").
// Used only by Tinyc._moduleArgv to relocate path arguments into
// the module FS when the OPFS backend is mounted; option values
// that are not paths (-l names, -D macros, -x languages) are never
// in these tables and pass through untouched.
const PATH_VALUE_OPTIONS = new Set([
  '-o', '-I', '-L', '-B', '-MF',
  '-include', '-isystem', '-idirafter', '-iquote',
  '-iprefix', '-iwithprefix', '-iwithprefixbefore',
]);

/** True when s is a joined path-option argument whose value is
 *  a URL: -I<url>, -L<url>, -isystem<url>. */
function isJoinedUrlArg(s) {
  return /^-[IL]https?:\/\//.test(s) ||
    s.startsWith('-isystemhttp://') || s.startsWith('-isystemhttps://');
}

/** The first URL argument in a compiler position of a callMain
 *  argument list, or null. Compiler positions are every argument
 *  before a "-run" plus the source argument right after it;
 *  arguments beyond that source are the program's own and are
 *  never compiler inputs, URL-shaped or not. */
function compilerUrlArg(list) {
  let i = 0;
  for (; i < list.length; i++) {
    if (list[i] === '-run') { i++; break; }
    if (isHttpUrl(list[i]) || isJoinedUrlArg(list[i])) return list[i];
  }
  if (i < list.length &&
      (isHttpUrl(list[i]) || isJoinedUrlArg(list[i]))) return list[i];
  return null;
}
const PATH_JOINED_OPTIONS = [
  '-iwithprefixbefore', '-iwithprefix', '-idirafter', '-isystem',
  '-iprefix', '-iquote', '-include', '-I', '-L', '-B', '-MF', '-o',
];

/** True when a callMain compiler span names at least one input
 *  file, in the parser's own terms: a bare argument (one not
 *  starting with '-'), the '-' stdin file, or an @listfile. The
 *  separate values of "-B" and "-mfloat-abi" are not files: those
 *  are the only options taking a separate value that
 *  tcc_parse_args processes without giving up its special-action
 *  returns, so their values are the only bare arguments that can
 *  appear in an invocation compiling nothing. */
function spanHasInputFile(span) {
  for (let i = 0; i < span.length; i++) {
    const a = span[i];
    if (a === '-B' || a === '-mfloat-abi') { i++; continue; }
    if (a === '-' || !a.startsWith('-')) return true;
  }
  return false;
}

/** The "module.name" keys the standalone run path's built-in
 *  import layers serve: the WASI shim's names under
 *  wasi_snapshot_preview1 and the default libc shims' names
 *  under env (buildWasmImports' layers 1 and 2; the libtcc1
 *  layer's names are the unit's own exports, supplied by the
 *  caller). Computed once from the shim builders themselves,
 *  so the set cannot drift from the layers it describes. */
let standaloneImportNamesCache = null;
function standaloneImportNames() {
  if (standaloneImportNamesCache) return standaloneImportNamesCache;
  const names = new Set();
  const holder = { memory: null, instance: null };
  for (const name of Object.keys(
    createWasiShim({}, holder, createDefaultByteIO()))) {
    names.add(`wasi_snapshot_preview1.${name}`);
  }
  const def = createDefaultShims({ holder });
  for (const name of Object.keys(def.env)) names.add(`env.${name}`);
  standaloneImportNamesCache = names;
  return names;
}

/** The library units a compiled wasm32 product's runnable JS
 *  form embeds (see Tinyc.exportRunnableJs). The walk starts
 *  at the main unit's own needed list and closes transitively,
 *  sorting each name into one of the two product levels. A
 *  name `readSysrootUnit` can read from the instance FS's
 *  sysroot library directory names a toolchain unit — one of
 *  the units the toolchain itself ships (the default
 *  libraries, libtcc1) — and toolchain units are embedded in
 *  the product file, the way a native product carries its
 *  default libraries statically. A name it cannot read is
 *  the user's own side module: a DLL-level product in its own
 *  right, which is never embedded — it goes into the
 *  product's needed list and leaves beside the bundle as its
 *  own complete file, for the bundle's runtime to load from
 *  the product's directory. The walk does not cross into a
 *  user unit: a side module file carries the toolchain part
 *  of its own closure (composed by this same walk when the
 *  library itself is exported), so nothing inside it is the
 *  main product's to embed, and its own user-level needed
 *  names are the runtime's to resolve beside the product in
 *  turn. The export does not fail for a user name: the
 *  runtime resolves it beside the bundle and fails there,
 *  naming it, when no such file is placed there.
 *
 *  A bundled unit's SIMD variant file (SIMD_VARIANT_FILES),
 *  when the sysroot carries it, is bundled with it — which
 *  variant runs is the loader's decision in the product's own
 *  context, not the exporting context's. 'libtcc1.tinyc.js',
 *  the toolchain's runtime support unit, is bundled when the
 *  closure imports its helpers, and only then: a product
 *  carries its own runtime, and a side module the product
 *  loads at run time carries its own copy in its own file —
 *  the main product never provides a runtime on a side
 *  module's behalf. When the sysroot cannot read it and the
 *  closure uses it, the export fails naming it, like any
 *  other unproducible name. Bytes that are neither a dylink
 *  unit nor a valid wasm module fail here naming the
 *  product. */
function runnableProductUnits(bytes, readSysrootUnit, libtcc1Exports) {
  const bundled = new Map();
  const needed = [];
  const bodies = [];
  const queue = [];
  const bundleUnit = (file, unitBytes) => {
    if (bundled.has(file)) return;
    bundled.set(file, unitBytes);
    const lib = libraryFromBytes('/probe', unitBytes);
    bodies.push(lib.bodyBytes);
    for (const dep of lib.manifest.needed ?? []) {
      queue.push({ name: dep });
    }
    const variant = SIMD_VARIANT_FILES.get(file);
    if (variant !== undefined && !bundled.has(variant)) {
      const variantBytes = readSysrootUnit(variant);
      if (variantBytes !== null && isDylinkUnit(variantBytes)) {
        bundleUnit(variant, variantBytes);
      }
    }
  };
  if (isDylinkUnit(bytes)) {
    const lib = libraryFromBytes('/probe', bytes);
    for (const dep of lib.manifest.needed ?? []) {
      queue.push({ name: dep });
    }
    bodies.push(lib.bodyBytes);
  } else {
    bodies.push(bytes);
  }
  const seen = new Set();
  while (queue.length) {
    const { name } = queue.shift();
    if (seen.has(name)) continue;
    seen.add(name);
    let hit = null;
    for (const form of libraryNameForms(name)) {
      const unitBytes = readSysrootUnit(form);
      if (unitBytes !== null && isDylinkUnit(unitBytes)) {
        hit = { file: form, unitBytes };
        break;
      }
    }
    if (hit !== null) {
      bundleUnit(hit.file, hit.unitBytes);
    } else if (!needed.includes(name)) {
      // A user side module: recorded, never embedded, and
      // the walk does not cross into it (see the header).
      needed.push(name);
    }
  }
  let usesLibtcc1 = false;
  let mainImports = null;
  for (const body of bodies) {
    let imports;
    try {
      imports = WebAssembly.Module.imports(new WebAssembly.Module(body));
    } catch (err) {
      throw new TinycError(
        `tinyc: exportRunnableJs: the product is neither a ` +
        `dylink unit nor a valid wasm module: ${err.message}`);
    }
    if (mainImports === null) mainImports = imports;
    if (!usesLibtcc1 && libtcc1Exports.size &&
        imports.some((i) => libtcc1Exports.has(i.name))) {
      usesLibtcc1 = true;
    }
  }
  if (!bundled.has('libtcc1.tinyc.js') && usesLibtcc1) {
    const unitBytes = readSysrootUnit('libtcc1.tinyc.js');
    if (unitBytes !== null && isDylinkUnit(unitBytes)) {
      bundleUnit('libtcc1.tinyc.js', unitBytes);
    } else {
      // libtcc1 is a toolchain unit: it is part of the file
      // or the product cannot run — the runtime never looks
      // for toolchain units beside the product.
      throw new TinycError(
        `tinyc: exportRunnableJs: the product uses libtcc1 ` +
        `helpers, but the sysroot provides no libtcc1 unit to ` +
        `embed in the product file`);
    }
  }
  // Whether running this product takes the process machinery
  // (createProcess: the dylink loader, the thread tiers, the
  // transport the JS library units speak to). A product takes
  // it when it is a dylink unit, when it embeds library units
  // the loader registers for it, or when its main module
  // imports a name the standalone run path's built-in layers
  // do not serve — the dylink ABI names, the pthread surface,
  // the dlfcn names, a library unit's own symbols. It also
  // takes it when the main module imports one of the async
  // transport shims: the standalone path supplies those names
  // too, but only the process path's JSPI-driven run can
  // drive them — on the synchronous standalone run their
  // promises would be dropped and the calls would read as
  // no-ops. A product none of these reach runs on the
  // standalone path, and its runnable JS form carries the
  // standalone runtime instead of the process runtime (see
  // Tinyc.exportRunnableJs).
  let usesProcessGroup = bundled.size > 0 || isDylinkUnit(bytes);
  if (!usesProcessGroup) {
    const servable = standaloneImportNames();
    usesProcessGroup = (mainImports ?? []).some((imp) =>
      !(imp.module === 'env' && libtcc1Exports.has(imp.name)) &&
      ((imp.module === 'env' && XPORT_ASYNC_SHIMS.has(imp.name)) ||
        !servable.has(`${imp.module}.${imp.name}`)));
  }
  return {
    bundled: [...bundled].map(([file, unitBytes]) => ({ file, bytes: unitBytes })),
    needed,
    usesProcessGroup,
  };
}

// ---------------------------------------------------------------------
// Instance
// ---------------------------------------------------------------------

export class Tinyc {
  constructor(bridge, { fs, io, target = DEFAULT_TARGET }) {
    this._bridge = bridge;
    this.fs = fs;
    // Session memory cache of dylink library units whose
    // write-back into the virtual FS failed: canonical path ->
    // unit-file envelope text. Every process of this instance
    // shares it (see TinycProcess._libraryMemCache); an entry
    // exists only while the virtual FS does not hold the unit.
    this._libraryMemCache = new Map();
    this._io = io;
    this.target = target;
    this._states = new Set();
    this._mainRunning = false;
    this._shims = new Map();
    this._fsBackend = 'memory';
    // The libtcc1 unit's exports, pre-instantiated for the
    // standalone run paths by _initLibtcc1 during load; null
    // when the sysroot carries no unit.
    this._libtcc1Exports = null;
  }

  get io() {
    return this._io;
  }

  /** True only for the wasm32 target: its compiled output is
   *  WebAssembly, which the browser itself instantiates and runs.
   *  All other targets compile to files only. */
  get canRun() {
    return isRunnableTarget(this.target);
  }

  get nativeMode() {
    return this._bridge.mode;
  }

  /** The backend mounted at "/opfs" in the native module's
   *  filesystem: 'opfs' when loadTinyc mounted the WasmFS OPFS
   *  backend there, 'memory' when it did not — the browser main
   *  thread, a browser without OPFS, and every non-Emscripten
   *  module land on 'memory'. Decided once per module by loadTinyc
   *  (see tryMountOpfsBackend). The module filesystem's root is the
   *  WasmFS memory backend in both cases; with 'opfs', the mirrored
   *  compile working set and every path handed to the native module
   *  are rooted at "/opfs" (bridge.moduleFsPrefix), so the working
   *  set lives on disk. */
  get fsBackend() {
    return this._fsBackend;
  }

  /** Replace the instance IO. out/err are module-level on the native
   *  side (Emscripten print/printErr were bound at load time to the
   *  functions this object delegates to), so swapping the delegates
   *  here reroutes native output for everything created afterwards
   *  and for callMain. */
  setIO(partial) {
    this._io = normalizeIO(partial, this._io);
    return this;
  }

  /** Register a custom shim on this instance: a JS function served
   *  as a wasm import for every later run made through this
   *  instance (state.run, callMain "-run"). `name` is a bare
   *  function name (module "env") or "module.name" for any other
   *  import module — including wasi_snapshot_preview1 entries. The
   *  function is called as fn(ctx, ...cArgs); see the runWasmModule
   *  section for the ctx convention and the layer priority.
   *  Registering the same name again replaces the previous shim. */
  registerShim(name, fn) {
    setShimEntry(this._shims, name, fn);
    return this;
  }

  /** Bulk form of registerShim: { name: fn, ... }. */
  registerShims(shims) {
    for (const [name, fn] of shimEntriesOf(shims)) {
      setShimEntry(this._shims, name, fn);
    }
    return this;
  }

  /** Remove an instance shim previously added with registerShim. */
  unregisterShim(name) {
    this._shims.delete(canonicalShimKey(name));
    return this;
  }

  // -- virtual FS shortcuts (full API on instance.fs) --
  addFile(path, content) { return this.fs.addFile(path, content); }
  addFileSync(path, content) { return this.fs.addFileSync(path, content); }
  addFileFromUrl(path, url, opts) { return this.fs.addFileFromUrl(path, url, opts); }
  registerIncludeDir(path) { return this.fs.registerIncludeDir(path); }
  hasFile(path) { return this.fs.hasFile(path); }
  readFile(path) { return this.fs.readFile(path); }
  readTextFile(path) { return this.fs.readTextFile(path); }
  readFileAsync(path) { return this.fs.readFileAsync(path); }
  readTextFileAsync(path) { return this.fs.readTextFileAsync(path); }
  removeFile(path) { return this.fs.removeFile(path); }
  clearFiles() { return this.fs.clear(); }
  listFiles(prefix) { return this.fs.listFiles(prefix); }

  /** Resolve once the virtual FS's queued store writes and deletes
   *  (from addFileSync / removeFile / clearFiles) have landed in the
   *  persistent store. */
  whenIdle() { return this.fs.whenIdle(); }

  /** Read a file out of the native module FS, where TCC writes
   *  its products: the bytes, or null when the module FS does not
   *  hold the path (or there is no module FS), in which case the
   *  caller falls back to the virtual FS copy. Presence is probed
   *  with FS.stat, never inferred from a failed read: stat reports
   *  a missing path as an ErrnoError on every WasmFS generation
   *  this package is built with, while readFile on the older
   *  generation abort()s on any failure — so a failed read means
   *  the read itself failed (a different errno, an abort, a
   *  broken FS object) and is thrown here naming the path and the
   *  cause, never mistaken for "not there" and never answered
   *  with a stale virtual FS mirror. */
  _readModuleFile(p, op) {
    const FS = this._bridge.native?.FS;
    if (!FS || typeof FS.readFile !== 'function') return null;
    const nativePath = this._bridge.modulePath(p);
    if (typeof FS.stat === 'function') {
      try {
        FS.stat(nativePath);
      } catch (err) {
        if (isModuleFsNotPresent(err)) return null;
        throw new TinycError(
          `tinyc: ${op}: cannot stat ${p} in the native module FS: ` +
          describeModuleFsError(err)
        );
      }
    }
    try {
      return FS.readFile(nativePath);
    } catch (err) {
      if (isModuleFsNotPresent(err)) return null;
      throw new TinycError(
        `tinyc: ${op}: reading ${p} from the native module FS failed: ` +
        describeModuleFsError(err)
      );
    }
  }

  /** The raw read behind exportFile, without the product-form
   *  gate: the package's own run and export paths read the
   *  products they are about to execute or compose through
   *  here. Not part of the public surface. */
  _exportFileRaw(path) {
    const p = normalizeVfsPath(path);
    // The module FS copy is authoritative: it is where TCC writes,
    // and a compile can rewrite a path the virtual FS already holds
    // a mirror of (TinycState.run writes the fixed DEFAULT_RUN_OUTPUT
    // on every call). Read it first and refresh the mirror; only a
    // path the module FS does not have falls back to the mirror.
    const bytes = this._readModuleFile(p, 'exportFile');
    if (bytes !== null) {
      this.fs.addFileSync(p, bytes);
      return this.fs.readFile(p);
    }
    if (this.fs.hasFile(p)) {
      try {
        return this.fs.readFile(p);
      } catch {
        throw new TinycError(
          `tinyc: ${p} is persisted in the virtual FS store but is not in ` +
          `the in-memory cache; read it with exportFileAsync() instead`
        );
      }
    }
    throw new TinycError(`tinyc: no such file in virtual FS: ${p}`);
  }

  /** _exportFileRaw, reading the content from the persistent
   *  store when it is not in the content cache. */
  async _exportFileRawAsync(path) {
    const p = normalizeVfsPath(path);
    const bytes = this._readModuleFile(p, 'exportFileAsync');
    if (bytes !== null) {
      this.fs.addFileSync(p, bytes);
      return bytes;
    }
    if (this.fs.hasFile(p)) return this.fs.readFileAsync(p);
    throw new TinycError(`tinyc: no such file in virtual FS: ${p}`);
  }

  /** Refuse to hand an intermediate form out of a wasm32
   *  instance as raw bytes. A dylink unit — a main product's
   *  or a library's — is a registration fragment with no
   *  runtime of its own, consumable only by this package's
   *  loader; a raw wasm module, an ELF object and an archive
   *  are intermediate forms the same way. A compiled product
   *  leaves a wasm32 instance in one of the two finished
   *  forms exportRunnableJs composes — the runnable JS bundle
   *  for a main product, the complete side module file for a
   *  library — and a finished form that sits in the virtual
   *  FS as a file reads out like any other file. Instances
   *  for the native targets are not gated: their products are
   *  finished platform binaries. */
  _assertExportable(p, bytes) {
    if (!this.canRun) return;
    let form = null;
    // A unit file is nothing but its registration: its text
    // opens with the registry prelude. A finished product
    // file opens with its runtime and merely contains
    // registrations, so it is not caught here.
    const head = textDecoder.decode(bytes.subarray(0, 96));
    if (head.trimStart().startsWith(`globalThis.${DYLINK_REGISTRY}`)) {
      form = 'a dylink unit';
    } else if (bytes.length >= 4 && bytes[0] === 0x00 &&
               bytes[1] === 0x61 && bytes[2] === 0x73 && bytes[3] === 0x6d) {
      form = 'a wasm module';
    } else if (bytes.length >= 4 && bytes[0] === 0x7f &&
               bytes[1] === 0x45 && bytes[2] === 0x4c && bytes[3] === 0x46) {
      form = 'an ELF object';
    } else if (bytes.length >= 8 &&
               textDecoder.decode(bytes.subarray(0, 8)) === '!<arch>\n') {
      form = 'an archive';
    }
    if (form !== null) {
      throw new TinycError(
        `tinyc: exportFile: ${p} holds ${form} — an intermediate form ` +
        `only this package's loader can consume; a compiled product ` +
        `leaves the package in a finished form composed by ` +
        `exportRunnableJs: the runnable JS bundle for a main product, ` +
        `the complete side module file for a library`);
    }
  }

  /** Read a file out of the virtual FS as bytes. With an
   *  Emscripten module, a file that only exists in the module FS
   *  is read from there and mirrored into the virtual FS. A file
   *  restored from the persistent store that is not in the
   *  content cache falls back to the module FS copy; when there
   *  is none either, the read fails naming exportFileAsync as
   *  the alternative. A read of the module FS copy that fails
   *  for a reason other than the file not being there fails
   *  naming that reason instead of falling back.
   *
   *  On a wasm32 instance the read refuses intermediate forms —
   *  a dylink unit, a raw wasm module, an ELF object, an
   *  archive: a compiled product leaves the package in a
   *  finished form composed by exportRunnableJs (see there),
   *  and a finished form that sits in the FS as a file reads
   *  as the product it is. Ordinary files — sources, objects'
   *  text output, anything the guest wrote — read as before,
   *  and on the native targets every product reads as before:
   *  a native product is a finished platform binary (including
   *  a Windows PE for the x86_64-windows target). */
  exportFile(path) {
    const p = normalizeVfsPath(path);
    const bytes = this._exportFileRaw(p);
    this._assertExportable(p, bytes);
    return bytes;
  }

  /** exportFile, reading the content from the persistent store
   *  when it is not in the content cache. The module-form gate
   *  applies exactly as in exportFile. */
  async exportFileAsync(path) {
    const p = normalizeVfsPath(path);
    const bytes = await this._exportFileRawAsync(p);
    this._assertExportable(p, bytes);
    return bytes;
  }

  /** exportFile as a Blob, e.g. for a download link or a File
   *  handed to another tool. */
  exportBlob(path, type = 'application/octet-stream') {
    return new Blob([this.exportFile(path)], { type });
  }

  /** The libtcc1 unit's export names, read from the unit file in
   *  this instance's sysroot; an empty set when the sysroot
   *  carries no readable unit. Cached per instance. */
  _libtcc1ExportNames() {
    if (this._libtcc1ExportNamesCache) return this._libtcc1ExportNamesCache;
    let names = new Set();
    try {
      const { manifest } = libraryFromBytes(
        '/sysroot/lib/libtcc1.tinyc.js',
        this.fs.readFile('/sysroot/lib/libtcc1.tinyc.js'));
      names = new Set((manifest.exports ?? []).map((e) => e.name));
    } catch { /* no readable unit: the set stays empty */ }
    this._libtcc1ExportNamesCache = names;
    return names;
  }

  /** The runnable product runtimes: options.runtime when given
   *  (a caller-supplied runtime text; it is the process runtime
   *  and carries neither of the other texts), otherwise the
   *  product-runtime asset envelope retrieved through the
   *  package transport (options.transport, options.baseUrl)
   *  from beside the package's files. The envelope carries the
   *  process runtime text, the standalone runtime text and the
   *  thread worker's script text side by side ({ runtime,
   *  runtimeLight, threadWorker }); an envelope predating a
   *  text yields null for it — a missing thread worker runs
   *  the product's threads on the simulated tier, and a
   *  missing standalone runtime composes every product with
   *  the process runtime. */
  async _runnableRuntime(options) {
    if (typeof options.runtime === 'string') {
      return { runtime: options.runtime, runtimeLight: null, threadWorker: null };
    }
    const transport = createTransport(options.transport);
    const url = assetUrl('product-runtime.tinyc.js', options.baseUrl);
    const asset = await retrieveAsset(transport, url, 'product-runtime');
    if (!asset || typeof asset.runtime !== 'string') {
      throw new TinycError(
        `tinyc: exportRunnableJs: the asset envelope at ${url} ` +
        `carries no product runtime`);
    }
    return {
      runtime: asset.runtime,
      runtimeLight: typeof asset.runtimeLight === 'string'
        ? asset.runtimeLight : null,
      threadWorker: typeof asset.threadWorker === 'string'
        ? asset.threadWorker : null,
    };
  }

  /** Export a compiled wasm32 product as a JS file and return
   *  its text. A compiled product leaves the package in one of
   *  two finished forms, both composed here:
   *
   *  - A main product leaves as a runnable JS bundle: a product
   *  runtime, the toolchain library units of the product's
   *  needed closure embedded after the runtime (their unit
   *  files, registering themselves with the loader), the
   *  product's bytes embedded as base64, and a trailer
   *  registering the product — its program name, its file
   *  name, its needed list and the bundled unit files. The
   *  file defines the global `TinycProduct`; entering main is
   *  the embedding page's call, `TinycProduct.run()`, which
   *  resolves with the exit code. The needed list names the
   *  user's own side modules: DLL-level products that are not
   *  part of this file — they are placed beside it, and the
   *  runtime loads them from the product's directory,
   *  following each module's own needed list in turn (the
   *  same channel serves a library the program opens with
   *  dlopen while it runs, which no needed list records).
   *
   *  - A side module (a -shared product) leaves as a complete
   *  side module file — the same finished form with the
   *  library identity: a product runtime, the toolchain units of its own
   *  closure embedded after the runtime (the module's own
   *  runtime, which no host supplies on its behalf), the
   *  module's own unit file, and a trailer registering the
   *  product with its identity. The file is loaded by name — a
   *  main product's needed list names it, or the program
   *  opens it with dlopen. Its needed list names the user's
   *  other side modules: peer files that stay independent
   *  files, placed beside it and loaded by name in turn; no
   *  product file embeds another product file.
   *
   *  Either form's trailer also records the product's
   *  identity, decided at link time: a main product is 'exe',
   *  a side module is 'library', and either linked with
   *  -rdynamic is 'dual' — one file usable in both roles, the
   *  way a native -rdynamic executable is both a program and
   *  a loadable library. The runtime judges by the recorded
   *  identity: run() refuses a pure library by name and
   *  refuses any product whose module exports no main;
   *  loading as a library (a needed entry, a guest's dlopen,
   *  the host's TinycProduct.dlopen) refuses a pure
   *  executable by name and never enters a loaded module's
   *  main — a load runs initializers only.
   *
   *  The runtime a product carries takes one of two
   *  forms, chosen by the product's own surface (see
   *  runnableProductUnits' usesProcessGroup): a product that
   *  reaches for the process machinery carries the process
   *  runtime — the same machinery that runs products in this
   *  package — with the thread worker's script text registered
   *  with it; a product that reaches for none of it carries the
   *  standalone runtime, which runs the product on the
   *  standalone run path and carries neither the process
   *  group nor the thread worker text.
   *
   *  Only the wasm32 target has these forms — its products are
   *  the ones a JS host runs. options: { baseUrl, transport,
   *  runtime } — runtime supplies the runtime text directly
   *  and skips the asset retrieval. A file that is neither a
   *  dylink unit nor a valid wasm module fails naming the
   *  reason instead of producing a file that cannot run. */
  async exportRunnableJs(path, options = {}) {
    const p = normalizeVfsPath(path);
    if (!isRunnableTarget(this.target)) {
      throw new TinycError(
        `tinyc: exportRunnableJs: the runnable JS product form ` +
        `exists only for the wasm32 target; this instance ` +
        `compiles for "${this.target}"`);
    }
    if (options.sideModules !== undefined) {
      throw new TinycError(
        `tinyc: exportRunnableJs: options.sideModules is not an ` +
        `export option: a side module is a finished product file ` +
        `in its own right — compose it with exportRunnableJs on ` +
        `the library's output and place the file beside the ` +
        `bundle; the bundle declares it by name and the runtime ` +
        `loads it from the product's directory`);
    }
    const bytes = await this._exportFileRawAsync(p);
    const fileName = p.slice(p.lastIndexOf('/') + 1);
    const readSysrootUnit = (file) => {
      const unitPath = `/sysroot/lib/${file}`;
      try {
        if (this.fs.hasFile(unitPath)) return this.fs.readFile(unitPath);
      } catch { /* not readable here: no unit from this path */ }
      return null;
    };
    // A -shared product composes as a side module file: the
    // same finished form as a main product's bundle, in the
    // library role — its own unit file rides in the file
    // itself (after the bundled toolchain units, before the
    // trailer), because a loader takes a library from its
    // unit registration, and the trailer registers the
    // product as a library rather than a program.
    const sideModule = isDylinkUnit(bytes) &&
      libraryFromBytes(p, bytes).meta.flavor === 2;
    const units = runnableProductUnits(
      bytes, readSysrootUnit, this._libtcc1ExportNames());
    const { runtime, runtimeLight, threadWorker } =
      await this._runnableRuntime(options);
    const name = fileName
      .replace(/\.tinyc\.js$/, '').replace(/\.wasm$/, '');
    // The product's identity, as the link recorded it in the
    // unit's manifest: 'library' for a side module, 'exe' for
    // a main module or a standalone module, 'dual' for either
    // form linked -rdynamic (usable in both roles). The
    // runtime judges both uses — run() and dlopen — by this
    // recorded identity, never by the file's posture alone.
    let identity = 'exe';
    if (isDylinkUnit(bytes)) {
      const meta = libraryFromBytes(p, bytes).meta;
      identity = meta.dual ? 'dual'
        : (meta.flavor === 2 ? 'library' : 'exe');
    }
    const descriptor = {
      name,
      fileName,
      needed: units.needed,
      bundled: units.bundled.map((u) => u.file),
      wasmBase64: bytesToBase64(bytes),
      identity,
    };
    // The runtime form follows the product's own surface
    // (runnableProductUnits): a product the process machinery
    // never reaches for carries the standalone runtime — no
    // process group, and no thread worker text, which only a
    // process's real tier spawns from. Every other product
    // carries the process runtime, with the thread worker
    // registered when the envelope provides one.
    const standalone = !units.usesProcessGroup && runtimeLight !== null;
    const runtimeText = standalone ? runtimeLight : runtime;
    let out = runtimeText.endsWith('\n') ? runtimeText : `${runtimeText}\n`;
    if (!standalone && threadWorker !== null) {
      out += `;TinycProduct.registerThreadWorker(` +
        `${JSON.stringify(threadWorker)});\n`;
    }
    for (const unit of units.bundled) {
      const text = textDecoder.decode(unit.bytes);
      out += text.endsWith('\n') ? text : `${text}\n`;
    }
    if (sideModule) {
      const own = textDecoder.decode(bytes);
      out += own.endsWith('\n') ? own : `${own}\n`;
    }
    out += `;TinycProduct.register(${JSON.stringify(descriptor)});\n`;
    return out;
  }

  /** Execute a wasm32 product already sitting in the virtual FS —
   *  a file produced by an earlier compile-to-file callMain, or one
   *  placed there with addFile — without recompiling. The product
   *  runs through the same execution path as the other run
   *  entry points (executeProductBytes): a dylink unit runs as
   *  a process's main module — the call returns a promise of
   *  the exit code, like TinycState.run — and a standalone
   *  module runs synchronously on the standalone path, so the
   *  shim stack is exactly the one "-run" uses: default libc
   *  shims, package-global shims, this instance's registered
   *  shims, then options.shims and options.imports. options:
   *  { args, entry, callArgs, env, imports, shims, stdin,
   *  heapBase, io } — args defaults to [path], and the path
   *  itself is the program name the product sees; io is a text
   *  IO partial (default: this instance's IO). Entry resolution
   *  follows the same convention as the other run paths
   *  (executeProductBytes, _callMainRun): an explicit entry
   *  wins; a module exporting _start runs there; a standalone
   *  product exporting main but no _start runs at main(0, 0) —
   *  it has no argv area. Returns the exit code for a _start
   *  module, main's return value for such a standalone
   *  product, or the named entry's return value. */
  runWasmFile(path, options = {}) {
    const p = normalizeVfsPath(path);
    const bytes = this._exportFileRaw(p);
    const io = normalizeIO(options.io, this._io);
    if (isDylinkUnit(bytes)) {
      const argv = options.args ?? [p];
      return executeProductBytes(this, bytes, {
        path: p,
        args: argv.slice(1).map(String),
        io,
        env: options.env,
        stdin: options.stdin,
        shims: options.shims,
        imports: options.imports,
        entry: options.entry,
        callArgs: options.callArgs,
        heapBase: options.heapBase,
      });
    }
    let entry = options.entry;
    let callArgs = options.callArgs;
    let module = bytes;
    if (entry === undefined) {
      module = new WebAssembly.Module(bytes);
      const names = new Set(
        WebAssembly.Module.exports(module).map((e) => e.name));
      if (!names.has('_start') && names.has('main')) {
        entry = 'main';
        callArgs = [0, 0];
      }
    }
    const result = runWasmModuleSync(module, {
      args: options.args ?? [p],
      entry,
      callArgs,
      env: options.env,
      shims: options.shims,
      imports: options.imports,
      stdin: options.stdin,
      heapBase: options.heapBase,
      fileSystem: instanceFileSystem(this),
      _instanceShims: this._shims,
      _libtcc1: this._libtcc1Exports,
      io: textIOToByteIO(io),
    });
    flushIO(io);
    if (typeof result === 'number') return result;
    return result?.exitCode ?? 0;
  }

  /** Instantiate the sysroot's libtcc1 unit on its own memory
   *  and table, for the standalone run paths: a standalone
   *  module runs without a process, so the runtime helpers its
   *  code imports — __divdi3 and family, the same names
   *  TinycProcess loads the unit for — are satisfied from this
   *  private instance's exports instead (buildWasmImports'
   *  lowest layer).  The unit's functions are pure computations
   *  over their arguments and keep their state in the
   *  instance's own memory.  Runs once during load, after the
   *  sysroot is staged; a sysroot without the unit leaves the
   *  names as missing imports, as before. */
  async _initLibtcc1() {
    const canonical = '/sysroot/lib/libtcc1.tinyc.js';
    if (!this.fs.hasFile(canonical)) return;
    let lib;
    try {
      lib = libraryFromBytes(canonical, this.fs.readFile(canonical));
    } catch {
      return;
    }
    if (lib.meta.kind !== 'wasm') return;
    const memory = new WebAssembly.Memory({
      initial: Math.max(1, Math.ceil(lib.meta.memSize / 65536)),
    });
    const table = new WebAssembly.Table({
      element: 'anyfunc', initial: lib.meta.tableSize,
    });
    let instance;
    try {
      ({ instance } = await WebAssembly.instantiate(lib.bodyBytes, {
        env: {
          memory,
          __indirect_function_table: table,
          __memory_base: new WebAssembly.Global({ value: 'i32' }, 0),
          __table_base: new WebAssembly.Global({ value: 'i32' }, 0),
        },
      }));
    } catch {
      return;
    }
    let rc;
    try {
      rc = instance.exports.__tinyc_dylink_init(0);
    } catch {
      return;
    }
    if (rc !== 0) return;
    const exports = {};
    for (const e of lib.meta.exports) {
      if (e.kind === 0 && typeof instance.exports[e.name] === 'function') {
        exports[e.name] = instance.exports[e.name];
      }
    }
    this._libtcc1Exports = exports;
  }

  /** Command-line mode: assemble argv like a shell would
   *  (argv[0] filled with the virtual binary path), with the
   *  instance defaults leading it (see _callMainDefaults), and
   *  call the exported main / tinyc_main. When the OPFS backend is
   *  mounted, path arguments are relocated under "/opfs" first
   *  (see _moduleArgv). Returns the exit code. main is not
   *  reentrant; a nested call (e.g. from an IO callback) throws.
   *  A "-run" argument on a non-wasm32 target is rejected by the
   *  glue layer with TinycRunNotSupportedError before the native
   *  module is called: that target can only compile to a file here.
   *  On the wasm32 target, "-run" is handled by the glue layer
   *  itself (see _callMainRun): the exported main never sees it.
   *  For "-run", the optional second argument forwards run options
   *  ({ shims, imports, stdin, heapBase }) to that execution. */
  callMain(args = [], options = {}) {
    if (!Array.isArray(args)) throw new TinycError('tinyc: callMain expects an array of arguments');
    const list = this._callMainDefaults(args.map(String));
    const urlArg = compilerUrlArg(list);
    if (urlArg) {
      throw new TinycError(
        `tinyc: callMain does not fetch URLs (${urlArg}); ` +
        'use callMainAsync() so the resource is fetched before compiling');
    }
    if (list.some((a) => a === '-run')) {
      if (!this.canRun) throw new TinycRunNotSupportedError(this.target);
      return this._callMainRun(list, options);
    }
    if (this._mainRunning) {
      throw new TinycError('tinyc: exported main is not reentrant (callMain already running)');
    }
    const argv = this._moduleArgv(list);
    this._mainRunning = true;
    try {
      const rc = this._bridge.callMain(argv);
      flushIO(this._io);
      return rc;
    } finally {
      this._mainRunning = false;
    }
  }

  /** The instance defaults that lead a callMain argument list
   *  compiling something — the same defaults createState applies
   *  to a fresh state, in the same order, so the command-line
   *  surface and the state surface compile and link the same way.
   *  A span naming no input file compiles nothing, and the
   *  defaults stay off it: tcc_parse_args reports a special
   *  action for such an invocation (the version print for
   *  "-v"/"--version", the help text for no arguments,
   *  OPT_PRINT_DIRS) only when nothing but its no-op options
   *  preceded it, so an injected "-nostdlib" or "-I" would turn
   *  `tcc --version` (exit 0) into a "no input files" error
   *  (exit 1):
   *
   *  - on a runnable target (wasm32-wasi), "-nostdlib": the
   *    target is freestanding — its sysroot carries no crt1.o /
   *    crti.o, and the run model enters a product through
   *    libtcc1 and the shim layer, never through a C runtime
   *    startup — so a hosted link through the exported main
   *    needs the flag createState sets on every state (see
   *    createState). Without it the link dies in
   *    tccelf_add_crtbegin ('crt1.o not found').
   *  - one "-I<dir>" per registered include directory (the
   *    sysroot's include directory among them, registered from
   *    the sysroot manifest at load): the exported main's
   *    baked-in system include paths name the build machine's
   *    install tree, which does not exist in the module FS, so
   *    without these a program that includes a standard header
   *    fails with 'include file ... not found' even though the
   *    headers are in the virtual FS.
   *
   *  A default the caller already named in the compiler span
   *  (the arguments before "-run", in either the joined or the
   *  separate form) is not repeated; the caller's arguments
   *  otherwise pass through untouched and keep their usual
   *  precedence. */
  _callMainDefaults(list) {
    const runIdx = list.indexOf('-run');
    const span = runIdx === -1 ? list : list.slice(0, runIdx);
    if (!spanHasInputFile(span)) return list;
    const head = [];
    if (isRunnableTarget(this.target) && !span.includes('-nostdlib')) {
      head.push('-nostdlib');
    }
    const named = new Set();
    for (let i = 0; i < span.length; i++) {
      const a = span[i];
      if (a === '-I' || a === '-isystem') {
        if (i + 1 < span.length) named.add(span[i + 1]);
      } else if (a.startsWith('-isystem') && a.length > '-isystem'.length) {
        named.add(a.slice('-isystem'.length));
      } else if (a.startsWith('-I') && a.length > '-I'.length) {
        named.add(a.slice('-I'.length));
      }
    }
    for (const dir of this.fs.getIncludeDirs()) {
      if (!named.has(dir)) head.push('-I' + dir);
    }
    return head.length ? [...head, ...list] : list;
  }

  /** Assemble the argv handed to the exported main. argv[0] is the
   *  virtual binary path. When the module FS has no prefix (memory
   *  backend) the arguments pass through exactly as given. When the
   *  OPFS backend is mounted (bridge.moduleFsPrefix set), every
   *  argument that names a file inside the module FS — argv[0], the
   *  values of path options in separate and joined form, --sysroot=
   *  values, and bare input-file arguments — is relocated under the
   *  prefix (bridge.modulePath), where the mirrored files actually
   *  live; all other arguments pass through untouched. */
  _moduleArgv(args) {
    const bridge = this._bridge;
    if (!bridge.moduleFsPrefix) return [VIRTUAL_BIN_PATH, ...args];
    const out = [bridge.modulePath(VIRTUAL_BIN_PATH)];
    let pathValueNext = false;
    for (const arg of args) {
      if (pathValueNext) {
        pathValueNext = false;
        out.push(arg.startsWith('-') ? arg : bridge.modulePath(arg));
        continue;
      }
      if (PATH_VALUE_OPTIONS.has(arg)) {
        pathValueNext = true;
        out.push(arg);
        continue;
      }
      if (arg.startsWith('--sysroot=')) {
        out.push('--sysroot=' + bridge.modulePath(arg.slice('--sysroot='.length)));
        continue;
      }
      const joined = PATH_JOINED_OPTIONS.find(
        (opt) => arg.length > opt.length && arg.startsWith(opt)
      );
      if (joined) {
        out.push(joined + bridge.modulePath(arg.slice(joined.length)));
        continue;
      }
      // A bare argument in compiler mode is an input file.
      if (!arg.startsWith('-') && arg.length > 0) {
        out.push(bridge.modulePath(arg));
        continue;
      }
      out.push(arg);
    }
    return out;
  }

  /** wasm32 "-run": the arguments before "-run" are compiler
   *  options, the one after it is the source file, and the rest are
   *  the program's arguments. The source is compiled to
   *  DEFAULT_RUN_OUTPUT through the exported main (without "-run"),
   *  then the product bytes are instantiated and executed in the
   *  host by runWasmModuleSync: a dylink product runs as a process
   *  main module, a standalone product is entered at _start when
   *  it exports one (the program arguments fed through the WASI
   *  args shim) and otherwise at main(0, 0) when it exports main.
   *  The instance's registered
   *  shims apply; options.shims / options.imports / options.stdin /
   *  options.heapBase forward per-run. Returns the compiler's exit
   *  code when compilation fails, otherwise the program's. */
  _callMainRun(args, options = {}) {
    const runIdx = args.indexOf('-run');
    const compileArgs = args.slice(0, runIdx);
    const [src, ...progArgs] = args.slice(runIdx + 1);
    if (!src) {
      throw new TinycError('tinyc: callMain: "-run" must be followed by a source file');
    }
    const rc = this.callMain([
      ...compileArgs,
      '-o', DEFAULT_RUN_OUTPUT, src,
    ]);
    if (rc !== 0) return rc;
    const bytes = this._exportFileRaw(DEFAULT_RUN_OUTPUT);
    if (isDylinkUnit(bytes)) {
      // The run paths always create threaded processes
      // (threads design §2.1); runMainModule therefore returns
      // a promise, which callMain propagates.
      const proc = this.createProcess({
        io: this._io,
        args: [src, ...progArgs],
        shims: options.shims,
        imports: options.imports,
        stdin: options.stdin,
        threads: true,
      });
      return Promise.resolve(
        proc.runMainModule(bytes, { path: DEFAULT_RUN_OUTPUT })).then((result) => {
          flushIO(this._io);
          if (typeof result === 'number') return result;
          return result?.exitCode ?? 0;
        });
    }
    // A standalone product has no _start: the entry is _start
    // when exported, else main(0, 0) when the module exports
    // main — the same entry convention executeProductBytes
    // applies to TinycState.run's standalone products. A
    // standalone main has no argv area, so it is called as
    // main(0, 0); a module exporting neither keeps the
    // no-_start error from runWasmInstance.
    let entry;
    let callArgs;
    const names = new Set(
      WebAssembly.Module.exports(new WebAssembly.Module(bytes)).map((e) => e.name));
    if (!names.has('_start') && names.has('main')) {
      entry = 'main';
      callArgs = [0, 0];
    }
    const result = runWasmModuleSync(bytes, {
      args: [src, ...progArgs],
      entry,
      callArgs,
      shims: options.shims,
      imports: options.imports,
      stdin: options.stdin,
      heapBase: options.heapBase,
      fileSystem: instanceFileSystem(this),
      _instanceShims: this._shims,
      _libtcc1: this._libtcc1Exports,
      io: textIOToByteIO(this._io),
    });
    flushIO(this._io);
    if (typeof result === 'number') return result;
    return result?.exitCode ?? 0;
  }

  /** Asynchronous callMain: like callMain, except that http(s)
   *  URL arguments in compiler positions are fetched first, the
   *  way the native compiler's add surfaces fetch them, and the
   *  synchronous compiler main then runs over local files alone.
   *  A URL given to -I / -isystem registers as an include
   *  directory, to -L as a library directory (separate or joined
   *  form); a bare URL names one file - a source, header, archive
   *  or object, or a zip package, which joins by form in package
   *  order, as with addFileFromUrl; -l names are fetched from the
   *  registered URL library directories. The include closure of
   *  the input files is fetched before compiling, so the compile
   *  itself never waits on the network. options.fetchImpl injects
   *  the fetch implementation, as on the TinycState URL methods.
   *  Arguments after a "-run" source are the program's own and
   *  pass through untouched. A fetched binary package cannot run
   *  through callMain (its program is staged, not compiled);
   *  addFileFromUrl on a state, then state.run(), is the route
   *  for those. */
  async callMainAsync(args = [], options = {}) {
    if (!Array.isArray(args)) {
      throw new TinycError('tinyc: callMainAsync expects an array of arguments');
    }
    const list = args.map(String);
    if (!compilerUrlArg(list)) return this.callMain(list, options);
    const fetchOpts = options.fetchImpl ? { fetchImpl: options.fetchImpl } : {};
    const state = this.createState();
    try {
      const libNames = [];
      const roots = [];
      // Materialize one bare URL file argument through the
      // scratch state; returns the arguments that replace it.
      const fileArgs = async (url) => {
        await state.addFileFromUrl(url, fetchOpts);
        if (state._urlStagedExec) {
          throw new TinycError(
            `tinyc: callMainAsync: ${url} is a binary package; ` +
            'use addFileFromUrl() on a state and run() for those');
        }
        const hash = sha256Hex(textEncoder.encode(url));
        const pkgRoot = `/url/${hash}/pkg`;
        if (this.fs.hasFile(`${pkgRoot}/.tinyc-pkg-entries`)) {
          const names = JSON.parse(
            this.fs.readTextFile(`${pkgRoot}/.tinyc-pkg-entries`));
          const out = [`-I${pkgRoot}`, `-L${pkgRoot}`];
          for (const name of names) {
            if (isSourceName(name) || isBinaryUnitName(name)) {
              out.push(`${pkgRoot}/${name}`);
              if (isSourceName(name)) roots.push(`${pkgRoot}/${name}`);
            }
          }
          return out;
        }
        const p = `/url/${hash}/${urlBasename(url)}`;
        roots.push(p);
        return [p];
      };
      const rewriteSpan = async (span) => {
        const out = [];
        for (let i = 0; i < span.length; i++) {
          const a = span[i];
          const next = span[i + 1];
          if ((a === '-I' || a === '-L' || a === '-isystem') &&
              next !== undefined && isHttpUrl(next)) {
            const mirror = a === '-I'
              ? await state.addIncludePathFromUrl(next, fetchOpts)
              : a === '-L'
                ? await state.addLibraryPathFromUrl(next, fetchOpts)
                : await state.addSysincludePathFromUrl(next, fetchOpts);
            out.push(a, mirror);
            i++;
            continue;
          }
          if (PATH_VALUE_OPTIONS.has(a) &&
              next !== undefined && isHttpUrl(next)) {
            throw new TinycError(
              `tinyc: callMainAsync: the value of ${a} cannot be a URL (${next})`);
          }
          if (isJoinedUrlArg(a)) {
            const opt = a.startsWith('-isystem') ? '-isystem' : a.slice(0, 2);
            const url = a.slice(opt.length);
            const mirror = opt === '-I'
              ? await state.addIncludePathFromUrl(url, fetchOpts)
              : opt === '-L'
                ? await state.addLibraryPathFromUrl(url, fetchOpts)
                : await state.addSysincludePathFromUrl(url, fetchOpts);
            out.push(opt + mirror);
            continue;
          }
          if (a === '-l' && next !== undefined) {
            libNames.push(next);
            out.push(a, next);
            i++;
            continue;
          }
          if (a.startsWith('-l') && a.length > 2) {
            libNames.push(a.slice(2));
            out.push(a);
            continue;
          }
          if (isHttpUrl(a)) {
            out.push(...await fileArgs(a));
            continue;
          }
          if (!a.startsWith('-')) roots.push(a);
          out.push(a);
        }
        return out;
      };
      const runIdx = list.indexOf('-run');
      let out;
      if (runIdx === -1) {
        out = await rewriteSpan(list);
      } else {
        const head = await rewriteSpan(list.slice(0, runIdx));
        const src = list[runIdx + 1];
        const tail = ['-run'];
        if (src !== undefined) {
          if (isHttpUrl(src)) {
            tail.push(...await fileArgs(src));
          } else {
            roots.push(src);
            tail.push(src);
          }
          tail.push(...list.slice(runIdx + 2));
        }
        out = [...head, ...tail];
      }
      for (const name of libNames) {
        await state.addLibraryAsync(name, fetchOpts);
      }
      await state._urlPrefetch(roots, null, fetchOpts);
      return this.callMain(out, options);
    } finally {
      state.delete();
    }
  }

  /** Create a dylink process attached to this instance: libraries
   *  resolve in this instance's virtual FS and the instance's
   *  registered shims apply to its modules. */
  createProcess(options = {}) {
    return new TinycProcess({ ...options, tinyc: this });
  }

  /** Fine-grained mode: create a TCCState, pre-loaded with the
   *  virtual FS include directories (registration order, ahead of
   *  the sysroot) and the instance error routing. */
  createState() {
    this._bridge.requireExport('tcc_new');
    const handle = this._bridge.call('tcc_new', 'number', [], []);
    if (!handle && this._bridge.mode !== 'mock') {
      throw new TinycError('tinyc: tcc_new returned null');
    }
    const state = new TinycState(this, handle ?? {});
    this._states.add(state);
    state._installErrorFunc();
    if (isRunnableTarget(this.target)) {
      // The wasm target is freestanding: no crt1.o/crti.o exist for
      // it anywhere, and this package's run model enters the product
      // through a named export, never through a C runtime startup.
      // Without -nostdlib, tcc_set_output_type for any non-MEMORY
      // type fails inside tccelf_add_crtbegin ('crt1.o not found')
      // and poisons the state's error count, which also makes the
      // next compile report failure. The backend's own test suite
      // drives the target with -nostdlib throughout; mirror that as
      // the state default here. Other targets keep the hosted
      // default: their EXE output does link the C runtime.
      state.setOptions('-nostdlib');
    }
    if (this._bridge.has('tcc_add_include_path')) {
      for (const dir of this.fs.getIncludeDirs()) state.addIncludePath(dir);
    }
    // Setup is done; compilation operations from here on are
    // recorded for run()'s replay.
    state._recording = true;
    return state;
  }

  _forgetState(state) {
    this._states.delete(state);
  }

  /** Convenience: compile one source string in a throwaway state. */
  compileString(source, { outputType = TCC_OUTPUT.MEMORY } = {}) {
    const state = this.createState();
    try {
      state.setOutputType(outputType);
      return state.compileString(source);
    } finally {
      state.delete();
    }
  }
}

// ---------------------------------------------------------------------
// Dylink processes
//
// A process is the unit a set of dylink modules runs in (design:
// wasm-dylink-design.md): one shared linear memory, one shared
// function table, a module registry, a global symbol table and one
// GOT global per cross-module symbol. Modules are base-relative —
// they import their memory base and table base — so the linker
// assigns both at load time. A module's instance, memory region and
// table slots are retained for the process's whole life; dlclose is
// bookkeeping, never unloading.
//
// A library is resolved per library (design §13): its unit file —
// the §3.4 metadata plus the module body as a base64 field, in the
// §14 envelope — is one file at the library's canonical location
// (/sysroot/<path> for a relative path), whatever produced it.
// Local copies live in the attached instance's virtual FS (or come
// from a standalone process's readModule callback); a miss is
// retrieved through the process's transport: the fetch transport
// reads the unit file as text and parses it, the script transport
// — file: pages — injects it as a script element and takes the
// registered manifest object.
// ---------------------------------------------------------------------

export class TinycDylinkError extends TinycError {
  constructor(message) {
    super(message);
    this.name = 'TinycDylinkError';
  }
}

/** The dylink ABI's own RTLD_* values (dlfcn.h). */
export const RTLD_LAZY = 1;
export const RTLD_NOW = 2;
export const RTLD_GLOBAL = 4;
export const RTLD_LOCAL = 8;
const RTLD_KNOWN = RTLD_LAZY | RTLD_NOW | RTLD_GLOBAL | RTLD_LOCAL;

// SHA-256 over a Uint8Array, as lowercase hex. Synchronous on
// purpose: manifest hash verification also runs on the guest
// dlopen path, which cannot await SubtleCrypto.
const SHA256_K = [
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
];
function sha256Hex(bytes) {
  const rotr = (x, n) => (x >>> n) | (x << (32 - n));
  let h0 = 0x6a09e667, h1 = 0xbb67ae85, h2 = 0x3c6ef372, h3 = 0xa54ff53a;
  let h4 = 0x510e527f, h5 = 0x9b05688c, h6 = 0x1f83d9ab, h7 = 0x5be0cd19;
  const bitLen = bytes.length * 8;
  const padded = new Uint8Array((((bytes.length + 9) + 63) >> 6) << 6);
  padded.set(bytes);
  padded[bytes.length] = 0x80;
  const pv = new DataView(padded.buffer);
  pv.setUint32(padded.length - 4, bitLen >>> 0);
  pv.setUint32(padded.length - 8, Math.floor(bitLen / 2 ** 32));
  const w = new Int32Array(64);
  for (let block = 0; block < padded.length; block += 64) {
    for (let t = 0; t < 16; t++) w[t] = pv.getInt32(block + t * 4);
    for (let t = 16; t < 64; t++) {
      const s0 = rotr(w[t - 15], 7) ^ rotr(w[t - 15], 18) ^ (w[t - 15] >>> 3);
      const s1 = rotr(w[t - 2], 17) ^ rotr(w[t - 2], 19) ^ (w[t - 2] >>> 10);
      w[t] = (w[t - 16] + s0 + w[t - 7] + s1) | 0;
    }
    let a = h0, b = h1, c = h2, d = h3, e = h4, f = h5, g = h6, h = h7;
    for (let t = 0; t < 64; t++) {
      const s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
      const ch = (e & f) ^ (~e & g);
      const t1 = (h + s1 + ch + SHA256_K[t] + w[t]) | 0;
      const s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
      const maj = (a & b) ^ (a & c) ^ (b & c);
      const t2 = (s0 + maj) | 0;
      h = g; g = f; f = e; e = (d + t1) | 0;
      d = c; c = b; b = a; a = (t1 + t2) | 0;
    }
    h0 = (h0 + a) | 0; h1 = (h1 + b) | 0; h2 = (h2 + c) | 0; h3 = (h3 + d) | 0;
    h4 = (h4 + e) | 0; h5 = (h5 + f) | 0; h6 = (h6 + g) | 0; h7 = (h7 + h) | 0;
  }
  return [h0, h1, h2, h3, h4, h5, h6, h7]
    .map((x) => (x >>> 0).toString(16).padStart(8, '0')).join('');
}

function base64ToBytes(b64) {
  const bin = atob(String(b64).replace(/\s+/g, ''));
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

function bytesToBase64(bytes) {
  let bin = '';
  const CHUNK = 0x8000;
  for (let i = 0; i < bytes.length; i += CHUNK) {
    bin += String.fromCharCode(...bytes.subarray(i, i + CHUNK));
  }
  return btoa(bin);
}

// The manifest envelope (design §14): a manifest file is a text
// file whose fixed form both serves over http(s) and executes as a
// classic script, registering the manifest object under the
// library's canonical path.
const DYLINK_REGISTRY = '__TINYC_DYLINK_REGISTRY__';

/** The index just past the JSON object that starts at `start`
 *  (text[start] is '{'): braces inside strings do not count. */
function scanJsonObjectEnd(text, start) {
  let depth = 0;
  let inString = false;
  let escaped = false;
  for (let i = start; i < text.length; i++) {
    const c = text[i];
    if (inString) {
      if (escaped) escaped = false;
      else if (c === '\\') escaped = true;
      else if (c === '"') inString = false;
      continue;
    }
    if (c === '"') inString = true;
    else if (c === '{') depth++;
    else if (c === '}') {
      depth--;
      if (depth === 0) return i + 1;
    }
  }
  return -1;
}

/** Every unit registration a file's text carries, in file
 *  order: [{ key, manifest }]. A unit file carries one
 *  registration — its own. A complete side module file carries
 *  several: the toolchain units of its dependency closure
 *  first (each registering under its own file name), its own
 *  registration last. Throws TinycDylinkError when the text
 *  carries no parseable registration. */
function parseManifestEnvelopes(text, where) {
  const marker = `${DYLINK_REGISTRY}[`;
  const out = [];
  let at = 0;
  for (;;) {
    const hit = text.indexOf(marker, at);
    if (hit < 0) break;
    let i = hit + marker.length;
    if (text[i] !== '"') { at = i; continue; }
    let keyEnd = i + 1;
    for (;;) {
      if (keyEnd >= text.length) break;
      if (text[keyEnd] === '\\') { keyEnd += 2; continue; }
      if (text[keyEnd] === '"') break;
      keyEnd++;
    }
    if (keyEnd >= text.length) break;
    let key;
    try {
      key = JSON.parse(text.slice(i, keyEnd + 1));
    } catch { at = keyEnd + 1; continue; }
    const eq = text.indexOf('=', keyEnd);
    const open = eq < 0 ? -1 : text.indexOf('{', eq);
    if (open < 0) break;
    const end = scanJsonObjectEnd(text, open);
    if (end < 0) break;
    let manifest;
    try {
      manifest = JSON.parse(text.slice(open, end));
    } catch (err) {
      throw new TinycDylinkError(
        `tinyc: manifest at ${where} does not parse: ${err.message}`);
    }
    out.push({ key, manifest });
    at = end;
  }
  if (!out.length) {
    throw new TinycDylinkError(
      `tinyc: manifest at ${where} is not in the envelope form`);
  }
  return out;
}

/** The manifest a registration list principally carries for
 *  `canonical`: the registration whose key names the same file
 *  (by base name), else the list's only registration, else its
 *  last — a composed file registers its principal unit last. */
function selectManifest(envelopes, canonical) {
  const base = String(canonical).slice(
    String(canonical).lastIndexOf('/') + 1);
  for (const entry of envelopes) {
    const keyBase = entry.key.slice(entry.key.lastIndexOf('/') + 1);
    if (keyBase === base) return entry.manifest;
  }
  return envelopes[envelopes.length - 1].manifest;
}

function parseManifestEnvelope(text, where) {
  return selectManifest(parseManifestEnvelopes(text, where), where);
}

function manifestEnvelopeText(canonical, manifest) {
  return `globalThis.${DYLINK_REGISTRY} ??= Object.create(null);\n` +
    `globalThis.${DYLINK_REGISTRY}[${JSON.stringify(canonical)}] = ${JSON.stringify(manifest)};\n`;
}

/** Evaluate a js-kind unit's implementation source and return
 *  the export table it registers. The source is a classic script
 *  body run with a CommonJS-style (module, exports) pair in
 *  scope; the functions it registers follow the shim convention,
 *  fn(ctx, ...cArgs). Evaluation is the js kind's load-time act:
 *  it happens wherever a module is instantiated — the process's
 *  own context for the coordinator's copy, and each thread
 *  worker for its replicas. */
function evaluateJsModule(sourceText, canonical) {
  const module = { exports: {} };
  const fn = new Function('module', 'exports', sourceText);
  fn(module, module.exports);
  const out = module.exports;
  if (!out || typeof out !== 'object') {
    throw new TinycDylinkError(
      `tinyc: the JS implementation of "${canonical}" did not ` +
      `register an export table (module.exports is not an object)`);
  }
  return out;
}

/** Validate a manifest object, decode its body and verify the
 *  recorded hash over the decoded bytes. Returns the library in the
 *  loader's internal shape: { meta, bodyBytes }.
 *
 *  Unit kinds (the manifest's "kind" field; absent means wasm):
 *  "wasm" carries a wasm body in "body"; "js" carries a JS
 *  implementation source in "js" and no wasm body; "mixed"
 *  carries both, and its export table declares each export's
 *  origin — "wasm" (the body provides it) or "js" (the JS source
 *  provides it, with a declared signature in "sig", and "async"
 *  when the implementation returns a promise). An export name
 *  declared with both origins is a duplicate definition and is
 *  refused here, by name. For a js unit the decoded body bytes
 *  are the source bytes, so the transport forms (manifest JSON,
 *  base64 body, SHA-256) are the wasm kind's own. */
function manifestToLibrary(manifest, canonical) {
  if (!manifest || typeof manifest !== 'object' || Array.isArray(manifest)) {
    throw new TinycDylinkError(`tinyc: manifest for "${canonical}" is not an object`);
  }
  if (manifest.version !== 1) {
    throw new TinycDylinkError(
      `tinyc: manifest for "${canonical}" has unsupported version ${manifest.version}`);
  }
  const kind = manifest.kind === undefined ? 'wasm' : String(manifest.kind);
  if (kind !== 'wasm' && kind !== 'js' && kind !== 'mixed') {
    throw new TinycDylinkError(
      `tinyc: manifest for "${canonical}" has unsupported kind "${manifest.kind}"`);
  }
  let sourceText = null;
  if (kind !== 'wasm') {
    if (typeof manifest.js !== 'string') {
      throw new TinycDylinkError(
        `tinyc: manifest for "${canonical}" is kind "${kind}" but carries no JS implementation ("js")`);
    }
    const jsBytes = base64ToBytes(manifest.js);
    if (typeof manifest.js_hash === 'string' &&
        sha256Hex(jsBytes) !== manifest.js_hash) {
      throw new TinycDylinkError(
        `tinyc: manifest for "${canonical}": JS implementation fails its recorded SHA-256 hash`);
    }
    sourceText = textDecoder.decode(jsBytes);
  }
  let bodyBytes;
  if (typeof manifest.body === 'string') {
    bodyBytes = base64ToBytes(manifest.body);
    if (typeof manifest.hash === 'string' && sha256Hex(bodyBytes) !== manifest.hash) {
      throw new TinycDylinkError(
        `tinyc: manifest for "${canonical}": body fails its recorded SHA-256 hash`);
    }
  } else if (kind === 'js') {
    bodyBytes = base64ToBytes(manifest.js);
  } else {
    throw new TinycDylinkError(`tinyc: manifest for "${canonical}" carries no body`);
  }
  const exportEntries = (Array.isArray(manifest.exports) ? manifest.exports : [])
    .map((e) => ({
      name: String(e.name), kind: e.kind | 0, value: e.value | 0,
      tls: e.tls ? 1 : 0,
      origin: e.origin === 'js' ? 'js' : 'wasm',
      sig: e.sig && Array.isArray(e.sig.params) && Array.isArray(e.sig.results)
        ? { params: e.sig.params.map(String), results: e.sig.results.map(String) }
        : null,
      async: e.async ? 1 : 0,
    }));
  {
    const origins = new Map();
    for (const e of exportEntries) {
      const prev = origins.get(e.name);
      if (prev !== undefined && prev !== e.origin) {
        throw new TinycDylinkError(
          `tinyc: manifest for "${canonical}": export "${e.name}" is ` +
          `defined twice, once by the wasm body and once by the JS ` +
          `implementation`);
      }
      origins.set(e.name, e.origin);
      if (e.origin === 'js') {
        if (kind === 'wasm') {
          throw new TinycDylinkError(
            `tinyc: manifest for "${canonical}": export "${e.name}" is ` +
            `declared with JS origin in a wasm-kind unit`);
        }
        if (!e.sig) {
          throw new TinycDylinkError(
            `tinyc: manifest for "${canonical}": JS export "${e.name}" ` +
            `declares no signature ("sig")`);
        }
      }
    }
    if (kind === 'js') {
      for (const e of exportEntries) {
        if (e.origin !== 'js') {
          throw new TinycDylinkError(
            `tinyc: manifest for "${canonical}": export "${e.name}" is ` +
            `declared with wasm origin in a js-kind unit`);
        }
      }
    }
  }
  const meta = {
    version: 1,
    kind,
    sourceText,
    flavor: manifest.flavor | 0,
    // The dual-identity bit the link recorded (see
    // wasm-link.c): 1 when the module was linked -rdynamic
    // and may therefore be used in the other role as well —
    // a main module loaded as a library, a side module
    // entered as a program. Absent (a unit written before
    // the field existed, or a link without the option): 0,
    // the pure identity the flavor names.
    dual: manifest.dual ? 1 : 0,
    memSize: manifest.mem_size | 0,
    memAlign: manifest.mem_align || 16,
    bssOff: manifest.bss_off | 0,
    bssSize: manifest.bss_size | 0,
    tableSize: manifest.table_size | 0,
    // The threaded revision's fields (threads design §3.2,
    // §7.2): stackSize is undefined on a pre-revision module,
    // which a threaded process refuses by name; the tls fields
    // are present only when the module has __thread variables.
    stackSize: typeof manifest.stack_size === 'number'
      ? manifest.stack_size | 0 : undefined,
    tlsSize: manifest.tls_size | 0,
    tlsAlign: manifest.tls_align || 4,
    tlsTemplate: typeof manifest.tls_template === 'string'
      ? base64ToBytes(manifest.tls_template) : null,
    needed: Array.isArray(manifest.needed) ? manifest.needed.map(String) : [],
    // The module's library search directories (the manifest's
    // search_dirs, the DT_RUNPATH analogue): undefined when the
    // manifest carries none — the loader then applies its
    // documented default (DEFAULT_SEARCH_DIRS).
    searchDirs: Array.isArray(manifest.search_dirs)
      ? manifest.search_dirs.map(String) : undefined,
    dataGotFunc: Array.isArray(manifest.data_got_func)
      ? manifest.data_got_func.map(String) : [],
    exports: exportEntries,
  };
  if (kind !== 'js' && !(meta.memSize > 0)) {
    throw new TinycDylinkError(
      `tinyc: manifest for "${canonical}" has an invalid layout (mem_size)`);
  }
  return { meta, bodyBytes };
}

/** A library from the bytes of its unit file (the manifest
 *  envelope text). Every loadable library — compiler-produced or
 *  translated — has this one form. Throws TinycDylinkError naming
 *  the reason when the bytes are not a valid unit file. */
function libraryFromBytes(canonical, bytes) {
  const envelopes = parseManifestEnvelopes(
    textDecoder.decode(bytes), `"${canonical}"`);
  const manifest = selectManifest(envelopes, canonical);
  const lib = manifestToLibrary(manifest, canonical);
  lib.manifest = manifest;
  return lib;
}

/** A library from file bytes of either loadable form: the
 *  unit envelope, or — when the bytes are a wasm binary — a
 *  clang side module. The unit form is tried first; the clang
 *  form's refusal (which names the actual defect) is what a
 *  wasm binary that is not a side module is reported by. */
function libraryFromAnyBytes(canonical, bytes) {
  try {
    return libraryFromBytes(canonical, bytes);
  } catch (unitErr) {
    if (isWasmBytes(bytes)) return clangLibraryFromBytes(canonical, bytes);
    throw unitErr;
  }
}

/** True when the bytes are a valid dylink unit file. */
function isDylinkUnit(bytes) {
  try {
    libraryFromBytes('/probe', bytes);
    return true;
  } catch {
    return false;
  }
}

// ---------------------------------------------------------------------
// Clang side modules (the standard wasm dylink form)
//
// A second loadable form next to the project's own units: a
// bare .wasm file produced by clang/wasm-ld as a shared library
// (the wasi route — a wasi-sdk style `clang --target=wasm32-wasi
// -shared -fPIC` product, its libc statically linked in, leaving
// only wasi_snapshot_preview1 and the dylink mechanism as its
// imports). Its layout travels in the module itself, in the
// "dylink.0" custom section, where a unit carries it in the
// manifest: memory/table sizes and alignments and the NEEDED
// name list. The loader builds the same library shape from it
// (see TinycProcess._loadClangModule for the load procedure,
// which differs from a unit's where the form does: no manifest
// export table exists before instantiation, so exports are
// registered from the instance, and every import must reconcile
// at load time).
// ---------------------------------------------------------------------

const DYLINK0_SUB = { MEM_INFO: 1, NEEDED: 2, EXPORT_INFO: 3, IMPORT_INFO: 4 };

/** Parse the "dylink.0" custom section of a wasm binary.
 *  Returns { memSize, memAlign, tableSize, tableAlign, needed }
 *  (alignments as the log2 values the section carries), or null
 *  when the module has no such section. Throws TinycDylinkError
 *  when a present section is malformed. */
function parseDylink0(bytes, canonical) {
  let p = 8;
  const uleb = () => {
    let v = 0, s = 0;
    for (;;) {
      if (p >= bytes.length) {
        throw new TinycDylinkError(
          `tinyc: module "${canonical}": truncated dylink.0 section`);
      }
      const c = bytes[p++];
      v += (c & 0x7f) * 2 ** s;
      if (!(c & 0x80)) return v;
      s += 7;
    }
  };
  const readStr = () => {
    const n = uleb();
    if (p + n > bytes.length) {
      throw new TinycDylinkError(
        `tinyc: module "${canonical}": truncated dylink.0 section`);
    }
    const t = textDecoder.decode(bytes.subarray(p, p + n));
    p += n;
    return t;
  };
  while (p < bytes.length) {
    const id = bytes[p++];
    const size = uleb();
    const end = p + size;
    if (id !== 0) { p = end; continue; }
    const name = readStr();
    if (name !== 'dylink.0') { p = end; continue; }
    const out = { memSize: 0, memAlign: 0, tableSize: 0, tableAlign: 0, needed: [] };
    while (p < end) {
      const sub = bytes[p++];
      const subSize = uleb();
      const subEnd = p + subSize;
      if (sub === DYLINK0_SUB.MEM_INFO) {
        out.memSize = uleb();
        out.memAlign = uleb();
        out.tableSize = uleb();
        out.tableAlign = uleb();
      } else if (sub === DYLINK0_SUB.NEEDED) {
        const n = uleb();
        for (let i = 0; i < n; i++) out.needed.push(readStr());
      }
      // EXPORT_INFO / IMPORT_INFO are advisory (they restate
      // what the module's own import/export sections declare);
      // the load reconciles against those sections directly.
      p = subEnd;
    }
    return out;
  }
  return null;
}

/** A library from the bytes of a clang/wasm-ld side module.
 *  Throws TinycDylinkError naming the reason when the bytes are
 *  not such a module: not wasm at all, no dylink.0 section (a
 *  standalone or main module), or a module that defines its own
 *  memory instead of importing the process's. */
function clangLibraryFromBytes(canonical, bytes) {
  if (bytes.length < 8 || bytes[0] !== 0 || bytes[1] !== 0x61 ||
      bytes[2] !== 0x73 || bytes[3] !== 0x6d) {
    throw new TinycDylinkError(
      `tinyc: "${canonical}" is not a wasm module`);
  }
  let wasmModule;
  try {
    wasmModule = new WebAssembly.Module(bytes);
  } catch (err) {
    throw new TinycDylinkError(
      `tinyc: "${canonical}" is not a valid wasm module: ${err.message}`);
  }
  const dylink = parseDylink0(bytes, canonical);
  if (!dylink) {
    throw new TinycDylinkError(
      `tinyc: "${canonical}" is a wasm module but not a clang/wasi ` +
      `side module: it has no "dylink.0" section`);
  }
  const imports = WebAssembly.Module.imports(wasmModule);
  if (!imports.some((i) => i.module === 'env' && i.name === 'memory' &&
      i.kind === 'memory')) {
    throw new TinycDylinkError(
      `tinyc: "${canonical}" is not a clang/wasi side module: it ` +
      `does not import its memory (env.memory)`);
  }
  const meta = {
    version: 1,
    kind: 'wasm',
    sourceText: null,
    flavor: 0,
    memSize: dylink.memSize,
    // dylink.0 carries alignments as log2; the unit manifest
    // carries them in bytes. A zero memSize is legitimate (a
    // module with no static data); the region is then empty
    // and only the bases matter.
    memAlign: dylink.memAlign > 0 ? 2 ** Math.min(dylink.memAlign, 16) : 16,
    bssOff: 0,
    bssSize: 0,
    tableSize: dylink.tableSize,
    stackSize: undefined,
    tlsSize: 0,
    tlsAlign: 4,
    tlsTemplate: null,
    needed: dylink.needed,
    searchDirs: undefined,
    dataGotFunc: [],
    // Filled in from the instance at load (see _loadClangModule);
    // the form carries no pre-instantiation export table.
    exports: [],
  };
  return { meta, bodyBytes: bytes, clang: true, wasmModule };
}

/** True when the bytes begin with the wasm magic — the signal
 *  to try the clang form after the unit form refuses them. */
function isWasmBytes(bytes) {
  return bytes.length >= 4 && bytes[0] === 0 && bytes[1] === 0x61 &&
    bytes[2] === 0x73 && bytes[3] === 0x6d;
}

/** The transport selection rule (design §14): a file: context uses
 *  the script transport, anything else uses fetch. An explicit
 *  "fetch" / "script" option overrides. */
function createTransport(option) {
  let kind = option ?? 'auto';
  if (kind === 'auto') {
    kind = 'fetch';
    try {
      if (typeof location !== 'undefined' && location.protocol === 'file:' &&
          typeof document !== 'undefined') {
        kind = 'script';
      }
    } catch { /* no location: fetch */ }
  }
  if (kind !== 'fetch' && kind !== 'script') {
    throw new TinycError(
      `tinyc: transport must be "auto", "fetch" or "script", not "${option}"`);
  }
  return {
    kind,
    /** Retrieve the manifest object served at `url` for the library
     *  whose canonical path (and registry key) is `canonical`. */
    async retrieveManifest(url, canonical) {
      if (kind === 'script') {
        const reg = globalThis[DYLINK_REGISTRY];
        if (reg && reg[canonical] !== undefined) return reg[canonical];
        if (typeof document === 'undefined' || !document.head) {
          throw new TinycDylinkError(
            `tinyc: the script transport needs a page main thread; cannot retrieve ${url}`);
        }
        const before = new Set(Object.keys(globalThis[DYLINK_REGISTRY] ?? {}));
        await new Promise((resolve, reject) => {
          const el = document.createElement('script');
          el.src = url;
          el.async = true;
          el.onload = () => { el.remove(); resolve(); };
          el.onerror = () => {
            el.remove();
            reject(new TinycDylinkError(
              `tinyc: cannot load library "${canonical}" from ${url} (script transport)`));
          };
          document.head.appendChild(el);
        });
        const registry = globalThis[DYLINK_REGISTRY] ?? {};
        if (registry[canonical] !== undefined) return registry[canonical];
        // A unit file registers under the name its producer gave
        // it (a compiler names its output file); the registration
        // the injected file just made is the manifest for this
        // library, and is recorded under the canonical path.
        const fresh = Object.keys(registry).filter((k) => !before.has(k));
        const base = canonical.slice(canonical.lastIndexOf('/') + 1);
        const principalKey = fresh.includes(canonical) ? canonical
          : fresh.find((k) =>
              k.slice(k.lastIndexOf('/') + 1) === base)
          ?? (fresh.length === 1 ? fresh[0] : null);
        if (principalKey === null) {
          throw new TinycDylinkError(
            `tinyc: manifest at ${url} did not register "${canonical}"`);
        }
        // A complete side module file carries its toolchain
        // units beside its own registration: they are part of
        // the file, and the loader looks runtime units up
        // under their canonical sysroot path — record the
        // carried units there.
        for (const k of fresh) {
          if (k === principalKey) continue;
          const carriedBase = k.slice(k.lastIndexOf('/') + 1);
          registry[`/sysroot/lib/${carriedBase}`] ??= registry[k];
        }
        registry[canonical] = registry[principalKey];
        return registry[canonical];
      }
      let text;
      try {
        const res = await fetch(url);
        if (!res.ok) throw new Error(`HTTP ${res.status}`);
        text = await res.text();
      } catch (err) {
        throw new TinycDylinkError(
          `tinyc: cannot load library "${canonical}" from ${url}: ${err.message}`);
      }
      const envelopes = parseManifestEnvelopes(text, url);
      const principal = selectManifest(envelopes, canonical);
      // The fetched text is not executed, so register the
      // units a complete side module file carries beside its
      // own registration by hand: under their own keys, and
      // under the canonical sysroot path the loader looks
      // runtime units up by.
      const registry = (globalThis[DYLINK_REGISTRY] ??=
        Object.create(null));
      for (const entry of envelopes) {
        if (entry.manifest === principal) continue;
        const carriedBase = entry.key.slice(
          entry.key.lastIndexOf('/') + 1);
        registry[entry.key] ??= entry.manifest;
        registry[`/sysroot/lib/${carriedBase}`] ??= entry.manifest;
      }
      return principal;
    },
  };
}

/* The compiler's own assets travel through the same transport as
 * library unit files (design §14): every asset arrives as an
 * envelope file — a classic script that registers its payload in
 * this registry — the compiler envelope under the key `tcc-<target>`
 * (the glue source text plus the module bytes as base64) and the
 * sysroot envelope under `sysroot-<target>` (the sysroot files'
 * bytes as base64, keyed by manifest source).
 * build-asset-envelopes.mjs generates both. The fetch transport
 * reads the envelope as text and parses the payload out of it
 * without executing it; the script transport injects it and reads
 * the registry. */
const ASSET_REGISTRY = '__TINYC_ASSET_REGISTRY__';

function assetRegistry() {
  return (globalThis[ASSET_REGISTRY] ??= Object.create(null));
}

/** Parse an asset envelope's payload out of its file text: the
 *  envelope is a classic script registering a JSON payload; the
 *  payload is the text between the first "{" and the last "}",
 *  read without executing the file. The one parse path, shared by
 *  the transport retrieval and the loadModule hook. */
function parseAssetEnvelopeText(text, url) {
  const start = text.indexOf('{');
  const end = text.lastIndexOf('}');
  if (start < 0 || end <= start) {
    throw new TinycError(
      `tinyc: asset envelope at ${url} is not in the envelope form`);
  }
  try {
    return JSON.parse(text.slice(start, end + 1));
  } catch (err) {
    throw new TinycError(
      `tinyc: asset envelope at ${url} does not parse: ${err.message}`);
  }
}

/** Retrieve one registered asset payload through the transport. The
 *  fetch side reads the envelope file as text and parses the
 *  registered object out of it without executing it, the same rule
 *  as for library manifests; the script side injects the envelope
 *  as a classic script and reads the registry. Returns null when
 *  the envelope carries no entry under `key`. A caller-supplied
 *  fetchImpl, when given, performs the fetch side's request. */
async function retrieveAsset(transport, url, key, fetchImpl) {
  const registry = assetRegistry();
  if (registry[key] !== undefined) return registry[key];
  if (transport.kind === 'fetch') {
    let text;
    try {
      const response = await (fetchImpl ?? globalThis.fetch)(url);
      if (!response.ok) {
        throw new TinycError(
          `tinyc: cannot load asset "${key}" from ${url}: HTTP ${response.status}`);
      }
      text = await response.text();
    } catch (err) {
      if (err instanceof TinycError) throw err;
      throw new TinycError(
        `tinyc: cannot load asset "${key}" from ${url}: ${err.message}`);
    }
    const payload = parseAssetEnvelopeText(text, url);
    registry[key] = payload;
    return payload;
  }
  const doc = globalThis.document;
  if (!doc?.createElement || typeof doc.createElement !== 'function') {
    throw new TinycError(
      `tinyc: the script transport needs a page main thread; cannot retrieve ${url}`);
  }
  await new Promise((resolve, reject) => {
    const el = doc.createElement('script');
    el.src = url;
    el.onload = () => { el.remove(); resolve(); };
    el.onerror = () => {
      el.remove();
      reject(new TinycError(
        `tinyc: cannot load asset "${key}" from ${url} (script transport)`));
    };
    doc.head.appendChild(el);
  });
  return registry[key] ?? null;
}

/** A module path spelling's canonical virtual-FS location: an
 *  absolute path is used as given; a relative path resolves
 *  against `baseDir`. Bare library *names* (no '/') are not
 *  resolved here — they go through the search directories in
 *  libraryCandidates. */
function canonicalModulePath(path, baseDir = '/sysroot') {
  if (typeof path !== 'string' || path.length === 0) {
    throw new TinycDylinkError('tinyc: module path must be a non-empty string');
  }
  return path.startsWith('/')
    ? normalizeVfsPath(path)
    : normalizeVfsPath(`${baseDir}/${path}`);
}

/** The default library search directories, applied when a
 *  module's manifest carries no search_dirs (manifests written
 *  before the field existed behave as if they carried the
 *  toolchain default): the module's own directory ($ORIGIN),
 *  the sysroot's lib directory, and the sysroot root — the
 *  historical landing spot for units placed at /sysroot/<name>. */
const DEFAULT_SEARCH_DIRS = ['$ORIGIN', 'lib', '.'];

/** The name forms a bare library name expands to, in try
 *  order. A name may be a full unit file name
 *  ('libside.tinyc.js') or a short name ('side'); the forms
 *  are the name as spelled, then (like dlopen("c") finding
 *  libc.so) its completions, staged so each adds only what
 *  is missing: first the '.tinyc.js' extension, when the
 *  name does not already end with it; then the 'lib' prefix
 *  on the extension-completed form, when the name does not
 *  already start with one (never 'liblib'). So 'side' gives
 *  'side', 'side.tinyc.js', 'libside.tinyc.js'; 'libside'
 *  gives 'libside', 'libside.tinyc.js' and stops there; a
 *  full 'libside.tinyc.js' gives only itself. */
export function libraryNameForms(name) {
  const forms = [name];
  const withExt = name.endsWith('.tinyc.js') ? name : `${name}.tinyc.js`;
  if (withExt !== name) forms.push(withExt);
  if (!name.startsWith('lib')) forms.push(`lib${withExt}`);
  return forms;
}

/** Load-time SIMD selection (the wasm rung of the acceleration
 *  ladder: dedicated instructions, then SIMD, then portable —
 *  one logic on every platform; a wasm module validates whole
 *  or not at all, so which file can be instantiated is chosen
 *  here, when a library name resolves). A library in this
 *  table ships a second unit file beside the canonical one:
 *  a merged module carrying both the SIMD and the portable
 *  implementations with in-library dispatch, so the guest's
 *  tinyc_mbedtls_set_accel() setting is honored inside it;
 *  the canonical file carries the portable implementation
 *  alone. Resolution prefers the merged file in the same
 *  directory when the engine validates the v128 probe
 *  module, and falls back to the canonical file whenever the
 *  merged file is absent or the probe fails. The probe runs
 *  once per loader realm and is cached. A path spelling (a
 *  name containing '/') names one specific file and is never
 *  rewritten. */
const SIMD_VARIANT_FILES = new Map([]);

const SIMD_PROBE_BYTES = new Uint8Array([
  0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
  0x01, 0x05, 0x01, 0x60, 0x00, 0x01, 0x7b,
  0x03, 0x02, 0x01, 0x00,
  0x07, 0x05, 0x01, 0x01, 0x66, 0x00, 0x00,
  0x0a, 0x16, 0x01, 0x14, 0x00, 0xfd, 0x0c,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x0b,
]);

let simdProbeCache = null;
function wasmSimdSupported() {
  if (simdProbeCache === null) {
    try {
      simdProbeCache = WebAssembly.validate(SIMD_PROBE_BYTES);
    } catch {
      simdProbeCache = false;
    }
  }
  return simdProbeCache;
}

function simdVariantFile(fileName) {
  const variant = SIMD_VARIANT_FILES.get(fileName);
  if (variant === undefined) return null;
  return wasmSimdSupported() ? variant : null;
}

/** A search-directory list resolved to absolute directories,
 *  in order: an entry is '$ORIGIN' — the reference module's
 *  directory, optionally with a subpath ('$ORIGIN/sub') — an
 *  absolute VFS path, or a directory relative to the sysroot
 *  root ('lib' means /sysroot/lib, '.' the sysroot root
 *  itself). A null originDir (no main module yet) leaves
 *  $ORIGIN entries with no referent: they contribute no
 *  directory. */
function searchDirsResolved(searchDirs, originDir) {
  const dirs = [];
  for (const entry of searchDirs ?? DEFAULT_SEARCH_DIRS) {
    let dir;
    if (entry === '$ORIGIN' || entry.startsWith('$ORIGIN/')) {
      if (originDir == null) continue;
      dir = entry === '$ORIGIN'
        ? originDir : `${originDir}/${entry.slice('$ORIGIN/'.length)}`;
    } else if (entry.startsWith('/')) {
      dir = entry;
    } else {
      dir = `/sysroot/${entry}`;
    }
    dir = normalizeVfsPath(dir);
    if (!dirs.includes(dir)) dirs.push(dir);
  }
  return dirs;
}

/** The candidate canonical paths for a library request, in
 *  search order. This enumerates the disk side of the one
 *  name-resolution rule shared by needed entries and dlopen
 *  (see TinycProcess._resolveLibraryLocal for the full rule,
 *  which interleaves the already-loaded modules, registered
 *  by file name, ahead of the disk at each name form).
 *
 *  A spelling containing '/' is a path, not a name. dlopen
 *  entries reject it by name before reaching here (a runtime
 *  lookup is by name; a path would bypass the manifest's
 *  search policy). A needed entry can still carry one — in a
 *  manifest written before needed recorded names only — and
 *  it resolves as it always has (absolute as given, relative
 *  against `pathBase`, the declaring module's directory) as
 *  the only candidate: the compatibility rule for old-format
 *  manifests. */
function libraryCandidates(name, searchDirs, originDir, pathBase) {
  if (typeof name !== 'string' || name.length === 0) {
    throw new TinycDylinkError('tinyc: module path must be a non-empty string');
  }
  if (name.includes('/')) {
    return [canonicalModulePath(name, pathBase ?? '/sysroot')];
  }
  const dirs = searchDirsResolved(searchDirs, originDir);
  const out = [];
  for (const form of libraryNameForms(name)) {
    for (const dir of dirs) {
      const candidate = normalizeVfsPath(`${dir}/${form}`);
      if (!out.includes(candidate)) out.push(candidate);
    }
  }
  return out;
}

function vfsDirname(p) {
  const i = p.lastIndexOf('/');
  return i <= 0 ? '/' : p.slice(0, i);
}

// A funcref table holds only wasm functions — a JS function cannot
// be stored in one. A JS function that has to be reachable through
// the table (a shim whose address is taken, a trap stub) therefore
// goes through a generated wasm wrapper of the function's type:
// a one-function module that imports the JS function and re-exports
// it. The type comes from the import entry of a module that
// imports the symbol, parsed from the module's own type and
// import sections; address-taken uses in a module share the C
// signature of its import of the same name.
const VALTYPE_NAMES = {
  0x7f: 'i32', 0x7e: 'i64', 0x7d: 'f32', 0x7c: 'f64',
  0x7b: 'v128', 0x70: 'funcref', 0x6f: 'externref',
};

function parseImportTypes(bytes) {
  const out = new Map();
  if (bytes.length < 8) return out;
  let p = 8;
  const uleb = () => {
    let v = 0, s = 0;
    for (;;) {
      const c = bytes[p++];
      v += (c & 0x7f) * 2 ** s;
      if (!(c & 0x80)) return v;
      s += 7;
    }
  };
  const str = () => {
    const n = uleb();
    const t = textDecoder.decode(bytes.subarray(p, p + n));
    p += n;
    return t;
  };
  let types = [];
  while (p < bytes.length) {
    const id = bytes[p++];
    const size = uleb();
    const end = p + size;
    if (id === 1) {
      const n = uleb();
      for (let i = 0; i < n; i++) {
        p++; // 0x60
        const np = uleb();
        const params = [];
        for (let j = 0; j < np; j++) params.push(VALTYPE_NAMES[bytes[p++]] ?? 'i32');
        const nr = uleb();
        const results = [];
        for (let j = 0; j < nr; j++) results.push(VALTYPE_NAMES[bytes[p++]] ?? 'i32');
        types.push({ params, results });
      }
    } else if (id === 2) {
      const n = uleb();
      for (let i = 0; i < n; i++) {
        const m = str();
        const name = str();
        const kind = bytes[p++];
        if (kind === 0) {
          const t = types[uleb()];
          if (t) out.set(`${m}.${name}`, t);
        } else if (kind === 1 || kind === 3) {
          p++; // limits flag (+ memory/table descriptor byte)
          if (kind === 3) p++;
        } else if (kind === 2) {
          p++;
          if (bytes[p - 1] & 1) p++;
        }
      }
    }
    p = end;
  }
  return out;
}

const VALTYPE_BYTES = { i32: 0x7f, i64: 0x7e, f32: 0x7d, f64: 0x7c, v128: 0x7b, funcref: 0x70, externref: 0x6f };
const DEFAULT_CALL_TYPE = { params: ['i32', 'i32', 'i32', 'i32'], results: ['i32'] };

function ulebBytes(v) {
  const out = [];
  do {
    let c = v % 128;
    v = Math.floor(v / 128);
    if (v) c |= 0x80;
    out.push(c);
  } while (v);
  return out;
}

/** Widen a module's memory import declaration to shared, for
 *  instantiation into a shared-memory (real-tier) process.
 *  Module bytes do not record the tier (threads design §2.1),
 *  and the backend declares the dylink memory import
 *  non-shared; the import's limits are rewritten here — flags
 *  gain the shared bit and a maximum of 65536 pages, matching
 *  the process memory — and every other byte is preserved.
 *  Returns the input unchanged when there is no memory import
 *  or it is already shared. */
function patchSharedMemoryImport(bytes) {
  const readUleb = (p) => {
    let v = 0, s = 0;
    for (;;) {
      const c = bytes[p++];
      v += (c & 0x7f) * 2 ** s;
      if (!(c & 0x80)) return [v, p];
      s += 7;
    }
  };
  let p = 8; // magic + version
  while (p < bytes.length) {
    const id = bytes[p];
    const [size, bodyStart] = readUleb(p + 1);
    if (id !== 2) { p = bodyStart + size; continue; }
    // Import section: find the memory import.
    let q = bodyStart;
    const [count, afterCount] = readUleb(q);
    q = afterCount;
    for (let i = 0; i < count; i++) {
      const [mlen, mp] = readUleb(q);
      const mod = textDecoder.decode(bytes.subarray(mp, mp + mlen));
      const [nlen, np] = readUleb(mp + mlen);
      const name = textDecoder.decode(bytes.subarray(np, np + nlen));
      const kindAt = np + nlen;
      const kind = bytes[kindAt];
      if (kind === 0x02 && name === 'memory') {
        const [flags, minAt] = readUleb(kindAt + 1);
        if (flags & 0x02) return bytes; // already shared
        const [min, afterMin] = readUleb(minAt);
        let entryEnd = afterMin;
        if (flags & 0x01) entryEnd = readUleb(afterMin)[1];
        const newEntry = [
          ...ulebBytes(mod.length), ...textEncoder.encode(mod),
          ...ulebBytes(name.length), ...textEncoder.encode(name),
          0x02, 0x03, ...ulebBytes(min), ...ulebBytes(65536),
        ];
        const sectionBody = [
          ...bytes.subarray(bodyStart, q),
          ...newEntry,
          ...bytes.subarray(entryEnd, bodyStart + size),
        ];
        return new Uint8Array([
          ...bytes.subarray(0, p),
          2, ...ulebBytes(sectionBody.length), ...sectionBody,
          ...bytes.subarray(bodyStart + size),
        ]);
      }
      // Skip this entry.
      let e = kindAt + 1;
      if (kind === 0x00) {
        e = readUleb(e)[1];                    // function: type index
      } else if (kind === 0x01) {
        e += 1;                                // table: element type
        const [f, m1] = readUleb(e);           //   then limits
        e = readUleb(m1)[1];
        if (f & 0x01) e = readUleb(e)[1];
      } else if (kind === 0x02) {
        const [f, m1] = readUleb(e);           // memory: limits
        e = readUleb(m1)[1];
        if (f & 0x01) e = readUleb(e)[1];
      } else if (kind === 0x03) {
        e += 2;                                // global: type + mutability
      }
      q = e;
    }
    return bytes; // no memory import
  }
  return bytes;
}

function makeWrapperFunction(jsFn, type) {
  const section = (id, body) => [id, ...ulebBytes(body.length), ...body];
  const vec = (items) => [...ulebBytes(items.length), ...items.flat()];
  const typeBody = [
    0x60,
    ...vec(type.params.map((t) => [VALTYPE_BYTES[t] ?? 0x7f])),
    ...vec(type.results.map((t) => [VALTYPE_BYTES[t] ?? 0x7f])),
  ];
  const name = (s) => [...ulebBytes(s.length), ...[...s].map((c) => c.charCodeAt(0))];
  const importBody = [...name('t'), ...name('f'), 0x00, 0x00];
  const codeBody = [
    0x00, // no locals
    ...type.params.flatMap((_, i) => [0x20, ...ulebBytes(i)]),
    0x10, 0x00, // call 0
    0x0b,
  ];
  const bytes = new Uint8Array([
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
    ...section(1, vec([typeBody])),
    ...section(2, vec([importBody])),
    ...section(3, vec([[0x00]])),
    ...section(7, vec([[...name('w'), 0x00, 0x01]])),
    ...section(10, vec([[...ulebBytes(codeBody.length), ...codeBody]])),
  ]);
  const inst = new WebAssembly.Instance(new WebAssembly.Module(bytes), { t: { f: jsFn } });
  return inst.exports.w;
}

// The table's slot 1: a plain wasm trap for calls through a null
// function pointer.
const NULL_STUB_FN = (() => {
  const bytes = new Uint8Array([
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
    0x01, 0x04, 0x01, 0x60, 0x00, 0x00,
    0x03, 0x02, 0x01, 0x00,
    0x07, 0x05, 0x01, 0x01, 0x74, 0x00, 0x00,
    0x0a, 0x05, 0x01, 0x03, 0x00, 0x00, 0x0b,
  ]);
  return new WebAssembly.Instance(new WebAssembly.Module(bytes), {}).exports.t;
})();

/** The real-tier probe (threads design §2.1): SharedArrayBuffer
 *  available, a shared memory actually constructible (the
 *  authoritative test), and a Worker constructor to host the
 *  threads. A file: context fails the first two by construction
 *  and is therefore always simulated — a consequence of the
 *  probe, not a special case. */
function probeRealTier() {
  if (typeof SharedArrayBuffer !== 'function') {
    return { ok: false, reason: 'SharedArrayBuffer is not available in this context' };
  }
  try {
    new WebAssembly.Memory({ initial: 1, maximum: 65536, shared: true });
  } catch (err) {
    return {
      ok: false,
      reason: `a shared WebAssembly.Memory cannot be constructed (${err.message})`,
    };
  }
  if (typeof Worker !== 'function') {
    return { ok: false, reason: 'the Worker constructor is not available in this context' };
  }
  return { ok: true };
}

/** Real-tier shared-memory control block word offsets (bytes)
 *  and thread-record word offsets (threads design §5). */
const CB_LOAD_SEQ = 0, CB_ACKS_DONE = 4, CB_LOAD_DONE = 8,
  CB_TASK_ADDR = 12, CB_CALL_SEQ = 16, CB_CALL_TASK_ADDR = 20,
  CB_CALL_DONE = 24, CB_STDIN_CURSOR = 28, CB_STDIN_ADDR = 32,
  CB_STDIN_LEN = 36, CB_LOAD_FAILED = 40;
const TR_STATE = 0, TR_EXIT = 4, TR_ACK = 8, TR_DETACHED = 12;
/** The thread-record directory (threads design §6.6): a
 *  block table of DIR_BLOCKS pointers; each block holds
 *  DIR_BLOCK_TIDS record addresses (32 KiB), reserved, zeroed
 *  and published by CAS on first use. The arithmetic cap is
 *  DIR_BLOCKS * DIR_BLOCK_TIDS = 33,554,432 cumulative
 *  thread ids. */
const DIR_BLOCK_TIDS = 8192, DIR_BLOCKS = 4096;
/** The host-call proxy block (threads design §5.7), one per
 *  thread in shared memory; the layout is shared with the
 *  worker-side stub in threads.mjs. */
const PX_STATE = 0, PX_GEN = 4, PX_STATUS = 8, PX_NARGS = 12,
  PX_RESTYPE = 16, PX_ARGTYPES = 20, PX_NAMELEN = 36,
  PX_NAME = 40, PX_ERRLEN = 168, PX_ERR = 172, PX_ARGS = 688,
  PX_RESULT = 816;
const PX_ERR_MAX = 512;
const PX_DONE = 2, PX_OK = 0, PX_ERROR = 1;
/** The thread-region allocator (threads design §3.1):
 *  exact-size free lists over a class table in shared
 *  memory, operated under the allocator spin lock — the
 *  header word at [520, 524) (§5.6). */
const REGION_CLASSES = 64;
const REGION_TABLE_SIZE = 16 + REGION_CLASSES * 16;
const REGION_ZERO_MAX = 4096;
const ALLOC_LOCK_WORD = 520;

/** The pthread shims that can block, supplied to a threaded
 *  simulated-tier process's modules wrapped in
 *  WebAssembly.Suspending (threads design §4.2). */
const SIM_BLOCKING_SHIMS = new Set([
  'pthread_join', 'pthread_mutex_lock', 'pthread_mutex_timedlock',
  'pthread_cond_wait', 'pthread_cond_timedwait', 'pthread_once',
  'pthread_spin_lock', 'sched_yield',
  'sem_wait', 'sem_timedwait',
  'pthread_rwlock_rdlock', 'pthread_rwlock_wrlock',
  'pthread_rwlock_timedrdlock', 'pthread_rwlock_timedwrlock',
  'pthread_barrier_wait',
]);

/** The transport shims (runtime-shims.mjs) whose operations
 *  wait on the platform fetch / WebSocket and are therefore
 *  async functions behind a synchronous socket signature. */
const XPORT_ASYNC_SHIMS = new Set([
  'tinyc_xport_send', 'tinyc_xport_recv',
  'tinyc_xport_poll', 'tinyc_xport_select',
]);

/** A dylink process. Created attached to a Tinyc instance
 *  (instance.createProcess: libraries resolve in the instance's
 *  virtual FS, retrievals write back into it, the instance's
 *  registered shims apply) or standalone (the internal
 *  createProcess: libraries resolve through
 *  options.readModule(canonicalPath) -> bytes — a retrieval
 *  hook the package's own run paths and product runtime supply,
 *  not an embedding option — and through retrieval from
 *  options.baseUrl).
 *
 *  options: { io, args, env, stdin, shims, imports, baseUrl,
 *  transport, readModule, threads, threadTier } — io is a text
 *  IO partial like the instance IO; args/env/stdin seed the
 *  process's WASI and libc layers; shims/imports are extra
 *  import layers with the runWasmModule priority (after the
 *  built-in layers, before symbol resolution); transport is
 *  "auto" | "fetch" | "script". threads defaults to false (the
 *  0.4.0 embedding contract: synchronous, creating-context
 *  execution); the run paths pass threads: true. threadTier
 *  may force 'simulated', or 'real' where the probe passes
 *  (threads design §2.1). */
export class TinycProcess {
  constructor(options = {}) {
    this._tinyc = options.tinyc ?? null;
    this._readModule = typeof options.readModule === 'function'
      ? options.readModule : null;
    // -- threading (threads design §2) --
    this._threaded = options.threads === true;
    this._jspi = typeof WebAssembly.promising === 'function' &&
      typeof WebAssembly.Suspending === 'function';
    this.threadTier = null;
    this._scheduler = null;
    if (this._threaded) {
      const probe = probeRealTier();
      const forced = options.threadTier ?? null;
      if (forced === 'real' && !probe.ok) {
        throw new TinycDylinkError(
          `tinyc: cannot create a real-tier threaded process: ${probe.reason}`);
      }
      if (forced !== null && forced !== 'real' && forced !== 'simulated') {
        throw new TinycDylinkError(
          `tinyc: threadTier must be "real" or "simulated", got "${forced}"`);
      }
      this.threadTier = forced ?? (probe.ok ? 'real' : 'simulated');
    }
    // A relative baseUrl resolves against the current context's
    // directory, like the package's other asset URLs.
    this._baseUrl = options.baseUrl ?? null;
    if (this._baseUrl !== null && !/^[a-zA-Z][a-zA-Z0-9+.-]*:/.test(this._baseUrl)) {
      const contextBase = SCRIPT_DIR_HREF ?? MODULE_URL ?? PAGE_DIR_HREF;
      if (contextBase) {
        try {
          this._baseUrl = new URL(dirHref(this._baseUrl), contextBase).href;
        } catch { /* keep as given; retrieval will name the failure */ }
      }
    }
    this._transport = createTransport(options.transport);
    this._args = (options.args ?? []).map(String);
    this._envOption = options.env ?? null;
    // A real-tier process's memory is shared, with the wasm32
    // maximum named (a shared memory must name one; §2.2).
    this.memory = this.threadTier === 'real'
      ? new WebAssembly.Memory({ initial: 1, maximum: 65536, shared: true })
      : new WebAssembly.Memory({ initial: 1 });
    this.table = new WebAssembly.Table({ element: 'anyfunc', initial: 2 });
    // Slot 0 stays null (the engine traps calls through it); slot 1
    // is the linker's stub for a null function pointer.
    this.table.set(1, NULL_STUB_FN);
    this._tableFree = 2;
    this._holder = { memory: this.memory, instance: null };
    // The shim allocator's frontier starts past the reserved
    // [0, 1024) span; module static regions are reserved from it.
    // The state itself lives in the memory's header words (threads
    // design §5.6), shared with every worker's shim set in the
    // real thread tier; this object is the accessor view over it.
    this._io = options.io ? normalizeIO(options.io) : null;
    this._byteIO = this._io ? textIOToByteIO(this._io) : createDefaultByteIO();
    // A process attached to an instance shares the instance's
    // virtual FS as its stdio file space: guest fopen reads and
    // writes land in the same files the host stages and reads
    // back. A standalone process gets the shim layer's private
    // in-memory file space instead. The same backing serves the
    // process's standalone runner (_runStandaloneModule), which
    // builds a fresh shim set per run.
    this._fileSystem = this._tinyc ? instanceFileSystem(this._tinyc) : undefined;
    // One error-number state for the process's shim sets: the
    // default set owns the guest's errno cell, and the pthread
    // set's semaphore functions record their failures into the
    // same state.
    this._errnoState = { value: 0, cell: 0 };
    // The resolver error number (h_errno) rides beside it:
    // one state for the process, owned by the default set.
    this._hErrnoState = { value: 0, cell: 0 };
    // The process's one stdio file space: the instance's
    // virtual FS when attached, else a private in-memory
    // store. Every shim set of the process reads and writes
    // this one space, and thread workers reach it through
    // the net-request channel (op 9), so the threads of a
    // process see the same files, as in a native process.
    this._processFileSystem = this._fileSystem ?? createMemoryFileSystem();
    // The process's WASI shim set: its fd layer works on the
    // same file space, so a file a guest writes through the
    // env shims is the file a WASI module opens, and vice versa.
    this._wasi = createWasiShim(
      { args: this._args, env: options.env ?? {}, stdin: options.stdin,
        fileSystem: this._processFileSystem },
      this._holder, this._byteIO);
    this._fsWrites = new Map();
    this._nextFsWrite = 1;
    const def = createDefaultShims({
      io: this._byteIO, holder: this._holder, stdin: options.stdin,
      env: options.env ?? {},
      heapBase: 1024, memoryAllocator: true,
      processTable: this.table,
      fileSystem: this._processFileSystem,
      errnoState: this._errnoState,
      hErrnoState: this._hErrnoState,
    });
    this._defaultEnv = def.env;
    this._allocatorState = def.allocatorState;
    this._reserveStatic = def.reserveStatic;
    this._defaultErrno = def.errnoState;
    this._defaultHErrno = def.hErrnoState;
    this._shimsOption = options.shims ?? null;
    this._importsOption = options.imports ?? null;
    // Host-supplied functions by "module.name" key, as bound
    // for this process's own instantiation (§5.7): in the
    // real tier the workers reach exactly these through the
    // proxy. Rebuilt by every _buildImports.
    this._hostProvidedFns = new Map();
    this._regionTableAddr = 0;  // §3.1 class table, on demand
    this._modules = new Map();      // canonical path -> record
    this._modulesByName = new Map(); // unit file name -> record (first loaded wins)
    this._handles = new Map();      // handle id -> record
    this._nextHandle = 1;
    this._globalSymbols = new Map(); // name -> { kind, value, record }
    this._got = new Map();          // "func:name"/"mem:name" -> entry
    this._stack = null;             // dylink stack for clang modules, on demand
    this._stubSlots = new Map();    // name -> table slot of its trap stub
    this._shimSlots = new Map();    // name -> table slot of a shim function
    this._wrapperSlots = new Map(); // JS function -> Map<typeKey, table slot>
    this._libraries = new Map();    // canonical path -> resolved library
    this._libraryErrors = new Map(); // canonical path -> why local bytes failed
    this._loadOrder = [];           // records in load-completion order
    this._main = null;
    this._dlerror = null;
    this._ended = false;
    // -- thread state (threads design §2.2, §6.6) --
    if (this._threaded) {
      // The main thread is id 1 and exists from creation; the
      // header counters start from it (§5.6).
      this._writeI32(HDR_TID_COUNTER, 1);
      if (this.threadTier === 'simulated') {
        this._scheduler = new Scheduler(this);
        this._scheduler.createMainThread();
        this._pthreadEnv = createSimPthreadShims(this, this._scheduler);
      } else {
        this._pthreadEnv = createCoordinatorPthreadShims();
        // Real tier: this process is the coordinator (§5.1).
        // Its shared-memory control block, key table and stdin
        // placement are set up lazily at the first run or load
        // that needs them — before the main module loads, the
        // allocator frontier is still inside the span the main
        // module's data image lands on.
        this._workerUrlOption = options.workerUrl ?? null;
        this._stdinOption = options.stdin ?? null;
        this._real = {
          workers: new Map(),   // tid -> { worker, recordAddr, alive, isMain }
          mainRun: null,        // { resolve } while a run is driven
          mainExited: false,    // main thread pthread_exited
          loadsInFlight: 0,
          loadQueue: [],        // pending load requests (serialized)
          spawnQueue: [],       // spawns gated on a load (§5.4)
          nextLoadSeq: 1,
          lastTaskIndex: 0,     // _loadOrder length at the last task
          callWaiters: new Map(), // call seq -> { resolve, reject }
          envMap: options.env ?? {},
          nextCallSeq: 1,
          control: 0,           // control block address (0 until setup)
          keyTableAddr: 0,
          dirAddr: 0,           // thread record directory
        };
        this._slotDesc = new Map(); // table slot -> descriptor, for replicas
      }
    }
  }

  /** The process's main module record, or null. */
  get mainModule() { return this._main; }

  /** The transport kind in use: "fetch" or "script". */
  get transportKind() { return this._transport.kind; }

  // -- memory / table frontiers -------------------------------------

  _ensureMemory(end) {
    const have = this.memory.buffer.byteLength;
    if (have < end) this.memory.grow(Math.ceil((end - have) / 65536));
  }

  _allocTable(n) {
    const base = this._tableFree;
    if (this.table.length < base + n) this.table.grow(base + n - this.table.length);
    this._tableFree = base + n;
    return base;
  }

  _allocTableSlot(fn) {
    const slot = this._allocTable(1);
    this.table.set(slot, fn);
    return slot;
  }

  _reserveForModule(meta, isMain) {
    if (isMain) {
      // The main module's base is architecturally 0; its span
      // includes the reserved [0, 1024) area.
      this._ensureMemory(meta.memSize);
      if (this._allocatorState.heapTop < meta.memSize) {
        this._allocatorState.heapTop = meta.memSize;
      }
      return 0;
    }
    return this._reserveStatic(meta.memSize, meta.memAlign || 16);
  }

  /** The process's dylink stack for foreign (clang) modules:
   *  one region reserved from the static frontier, and the
   *  mutable __stack_pointer global over its top. Created on
   *  first use. The bounds are also what the linker-provided
   *  GOT.mem symbols __stack_low/__stack_high resolve to for
   *  such modules. 1 MiB, the project's default stack size. */
  _dylinkStack() {
    if (!this._stack) {
      const size = 1048576;
      const low = this._reserveStatic(size, 16);
      this._stack = {
        low, high: low + size,
        global: new WebAssembly.Global(
          { value: 'i32', mutable: true }, low + size),
      };
    }
    return this._stack;
  }

  // -- memory words ---------------------------------------------------

  _readI32(addr) {
    return new DataView(this.memory.buffer).getInt32(addr, true);
  }

  _writeI32(addr, value) {
    new DataView(this.memory.buffer).setInt32(addr, value | 0, true);
  }

  // -- per-(thread, module) state (threads design §3.1, §7.2) ---------

  /** The thread's TLS area for a module, allocated and
   *  initialized (template bytes, zeroed tail) on first use —
   *  the later of thread creation and module load is when the
   *  callers invoke this. Areas come from the thread-region
   *  allocator (§3.1) and return to it when the thread is
   *  reaped. */
  _tlsAreaFor(tid, record) {
    let addr = record.tlsAreas.get(tid);
    if (addr === undefined) {
      addr = this._regionAlloc(record.meta.tlsSize, record.meta.tlsAlign || 4);
      const m = new Uint8Array(this.memory.buffer);
      m.fill(0, addr, addr + record.meta.tlsSize);
      if (record.meta.tlsTemplate) {
        m.set(record.meta.tlsTemplate.subarray(
          0, Math.min(record.meta.tlsTemplate.length, record.meta.tlsSize)),
          addr);
      }
      record.tlsAreas.set(tid, addr);
    }
    return addr;
  }

  /** A created thread's stack region for a module (§3.1): the
   *  main thread uses the module's baked span and has no
   *  region. Regions come from the thread-region allocator
   *  and return to it when the thread is reaped. */
  _stackRegionFor(tid, record) {
    let base = record.stackRegions.get(tid);
    if (base === undefined) {
      base = this._regionAlloc(record.meta.stackSize, 16);
      record.stackRegions.set(tid, base);
    }
    return base;
  }

  /** Point every GOT.tls global at the given thread's areas:
   *  (the defining module's area for the thread) + (the
   *  symbol's offset in the definer's span). */
  _refreshGotTls(tid) {
    for (const [key, e] of this._got) {
      if (!key.startsWith('tls:') || !e.definer) continue;
      e.global.value = this._tlsAreaFor(tid, e.definer) + e.offset;
    }
  }

  /** The address a symbol-table entry names for the given
   *  thread: a TLS variable lives in the definer's per-thread
   *  area at its span offset; anything else is its recorded
   *  value. */
  _symbolAddress(entry, tid) {
    if (entry.tls) {
      const area = entry.record.tlsAreas.get(tid);
      return (area ?? 0) + entry.value;
    }
    return entry.value;
  }

  /** The thread id a host-side lookup acts for: the scheduler's
   *  context owner in a threaded process, else the single
   *  thread. */
  _actingTid() {
    return this._scheduler?.contextOwner?.id ?? 1;
  }

  /** Make a thread's execution state current (§4.3): for every
   *  loaded module, swap the instance's stack pointer to the
   *  thread's saved value (capturing the outgoing thread's),
   *  install its TLS base, and refresh the GOT.tls globals. */
  _installThreadContext(thread) {
    const sched = this._scheduler;
    if (!sched || sched.contextOwner === thread) return;
    const prev = sched.contextOwner;
    for (const record of this._loadOrder) {
      const inst = record.instance;
      if (!inst) continue;
      const swap = inst.exports.__tinyc_dylink_swap_sp;
      if (typeof swap === 'function') {
        let incoming = thread.savedSp.get(record);
        if (incoming === undefined && record.stackRegions.has(thread.id)) {
          incoming = record.stackRegions.get(thread.id) + record.meta.stackSize;
        }
        if (incoming !== undefined) {
          const prevSp = swap(incoming);
          if (prev && prev !== thread) prev.savedSp.set(record, prevSp);
        }
      }
      if (record.tlsBaseGlobal) {
        const area = record.tlsAreas.get(thread.id);
        if (area !== undefined) record.tlsBaseGlobal.value = area;
      }
    }
    this._refreshGotTls(thread.id);
    sched.contextOwner = thread;
  }

  /** Allocate a created thread's per-module state and queue it
   *  for the rotation (simulated tier). The thread's entry is
   *  the start routine reached through the process table. */
  _createThread(startSlot, arg, detached) {
    const sched = this._scheduler;
    const id = this._readI32(HDR_TID_COUNTER) + 1;
    this._writeI32(HDR_TID_COUNTER, id);
    const thread = new ThreadRecord(id);
    thread.detached = detached;
    thread.keyValuesAddr = this._regionAlloc(128 * 4, 4);
    for (const record of this._loadOrder) {
      if (record.meta.stackSize !== undefined && id !== 1) {
        this._stackRegionFor(id, record);
      }
      if (record.meta.tlsSize > 0) this._tlsAreaFor(id, record);
    }
    thread.invoke = () => {
      const fn = this.table.get(startSlot);
      if (typeof fn !== 'function') {
        throw new TinycDylinkError(
          `tinyc: pthread_create: table slot ${startSlot} does not ` +
          `hold a function`);
      }
      if (this._jspi) return WebAssembly.promising(fn)(arg);
      return Promise.resolve(fn(arg));
    };
    sched.threads.set(id, thread);
    sched.runnable.push(thread);
    sched.kick();
    sched._nudge();
    return id;
  }

  // -- dlerror --------------------------------------------------------

  _setDlerror(message) {
    this._dlerror = String(message);
    // The fixed per-process buffer at [256, 512): inside the
    // reserved span, below every module's data and below the shim
    // allocator's frontier.
    const bytes = textEncoder.encode(this._dlerror.slice(0, 253));
    const m = new Uint8Array(this.memory.buffer);
    m.set(bytes, 256);
    m[256 + bytes.length] = 0;
  }

  _takeDlerrorPtr() {
    if (this._dlerror == null) return 0;
    this._dlerror = null;
    return 256;
  }

  _readCString(ptr, max = 1 << 16) {
    const m = new Uint8Array(this.memory.buffer);
    let end = ptr;
    while (end < m.length && end - ptr < max && m[end] !== 0) end++;
    return textDecoder.decode(m.slice(ptr, end));
  }

  // -- library resolution (design §13) --------------------------------

  /** The session memory cache of retrieved library units whose
   *  write-back into the virtual FS failed: canonical path ->
   *  unit-file envelope text (the exact text the write-back
   *  tried to store; its body was hash-verified at retrieval).
   *  The cache lives on the attached instance — the session
   *  owning the virtual FS — so all of the instance's processes
   *  share it. A standalone process has no virtual FS and never
   *  writes back, so it has no cache either. */
  _libraryMemCache() {
    const t = this._tinyc;
    if (!t) return null;
    return (t._libraryMemCache ??= new Map());
  }

  /** A library from local sources only — the resolved cache, the
   *  script registry, the attached instance's virtual FS, the
   *  readModule callback, the session memory cache of units
   *  whose write-back failed. A local file that fails its
   *  integrity check counts as absent; the reason is remembered
   *  for error messages. Returns null when nothing usable is
   *  local. */
  _libraryLocal(canonical) {
    const cached = this._libraries.get(canonical);
    if (cached) return cached;
    let lib = null;
    const reg = globalThis[DYLINK_REGISTRY];
    if (reg && reg[canonical] !== undefined) {
      try {
        lib = manifestToLibrary(reg[canonical], canonical);
        lib.manifest = reg[canonical];
      } catch (err) {
        this._libraryErrors.set(canonical, err.message);
      }
    }
    if (!lib && this._tinyc?.fs.hasFile(canonical)) {
      let bytes = null;
      try { bytes = this._tinyc.fs.readFile(canonical); } catch { bytes = null; }
      if (bytes) {
        try {
          lib = libraryFromAnyBytes(canonical, bytes);
        } catch (err) {
          this._libraryErrors.set(canonical, err.message);
        }
      }
    }
    if (!lib && this._tinyc) {
      // A library the compiler just wrote lives in the module
      // FS until a read mirrors it into the virtual FS; the
      // instance's raw read performs that mirror, so a freshly
      // compiled library is local to the process — its bytes
      // never leave the package for the process to find it.
      let bytes = null;
      try { bytes = this._tinyc._exportFileRaw(canonical); } catch { bytes = null; }
      if (bytes) {
        try {
          lib = libraryFromAnyBytes(canonical, bytes);
        } catch (err) {
          this._libraryErrors.set(canonical, err.message);
        }
      }
    }
    if (!lib && this._readModule) {
      const bytes = this._readModule(canonical);
      if (bytes) {
        try {
          lib = libraryFromAnyBytes(canonical, bytes);
        } catch (err) {
          this._libraryErrors.set(canonical, err.message);
        }
      }
    }
    if (!lib) {
      const memCache = this._libraryMemCache();
      const text = memCache?.get(canonical);
      if (text !== undefined) {
        try {
          lib = libraryFromAnyBytes(canonical, textEncoder.encode(text));
        } catch (err) {
          this._libraryErrors.set(canonical, err.message);
        }
        if (lib && this._tinyc) {
          // A memory hit retries the write-back: the unit
          // belongs in the virtual FS, and a write that lands
          // now evicts the memory entry (later loads read the
          // FS copy); a write that still fails keeps it.
          try {
            this._tinyc.fs.addFileSync(canonical, text);
            memCache.delete(canonical);
          } catch { /* still unwritable: keep the memory entry */ }
        }
      }
    }
    if (lib) {
      this._libraries.set(canonical, lib);
      this._libraryErrors.delete(canonical);
    }
    return lib;
  }

  /** The search scope of one module's needed entries: its own
   *  manifest's search_dirs, with $ORIGIN at its own directory.
   *  Each module's recorded names resolve through its own list
   *  (the DT_RUNPATH rule: the list applies to the carrying
   *  module's direct dependencies). */
  _neededScope(lib, canonical) {
    const dir = vfsDirname(canonical);
    return { searchDirs: lib.meta.searchDirs, originDir: dir, pathBase: dir };
  }

  /** The process's dlopen search scope: the main module's
   *  manifest search_dirs, with $ORIGIN at the main module's
   *  directory — a process's library search range follows its
   *  main module, whoever calls dlopen (a guest module, the
   *  host, a worker request). Before a main module exists the
   *  default list applies and $ORIGIN has no referent, so it
   *  contributes no candidate. (dlopen entries reject path
   *  spellings by name before resolving; a path spelling that
   *  still reaches resolution through this scope keeps its
   *  historical base, '/sysroot'.) */
  _processSearch() {
    const main = this._main;
    return {
      searchDirs: main?.meta.searchDirs,
      originDir: main ? vfsDirname(main.canonical) : null,
      pathBase: '/sysroot',
    };
  }

  /** Resolve a library name against local sources, through
   *  the given search scope. Returns the winning candidate's
   *  canonical path, or null when no candidate is local.
   *
   *  The one resolution rule, shared by needed entries and
   *  dlopen: the candidate name forms (libraryNameForms) are
   *  tried in order, and each form is looked up in two sources
   *  in order — first among the modules already loaded into
   *  this process, by file name (a module is registered under
   *  the file name of the unit it was loaded from, wherever
   *  that unit lives: see _registerModuleName), then on disk
   *  through the scope's search directories in order. The
   *  first hit wins, so an earlier name form found loaded
   *  beats a later form found on disk, and within one form a
   *  loaded module beats the disk. One refinement: a form
   *  naming a unit with a SIMD variant (SIMD_VARIANT_FILES)
   *  tries the variant file first, within the same form, when
   *  the engine supports v128 — the load-time rung of the
   *  acceleration ladder, shared by needed entries and
   *  dlopen alike. A spelling containing '/'
   *  is an old-format needed entry, not a name: it resolves
   *  to its single historical location (see
   *  libraryCandidates). */
  _resolveLibraryLocal(name, scope) {
    if (name.includes('/')) {
      const candidate = canonicalModulePath(name, scope.pathBase ?? '/sysroot');
      return this._libraryLocal(candidate) ? candidate : null;
    }
    const dirs = searchDirsResolved(scope.searchDirs, scope.originDir);
    for (const form of libraryNameForms(name)) {
      // SIMD variant first within its form (see
      // SIMD_VARIANT_FILES): a loaded variant beats the disk,
      // and any variant hit beats the canonical file of the
      // same form; the canonical file remains the fallback
      // whenever no variant is present.
      const variant = simdVariantFile(form);
      if (variant !== null) {
        const loadedV = this._modulesByName.get(variant);
        if (loadedV) return loadedV.canonical;
        for (const dir of dirs) {
          const candidate = normalizeVfsPath(`${dir}/${variant}`);
          if (this._libraryLocal(candidate)) return candidate;
        }
      }
      const loaded = this._modulesByName.get(form);
      if (loaded) return loaded.canonical;
      for (const dir of dirs) {
        const candidate = normalizeVfsPath(`${dir}/${form}`);
        if (this._libraryLocal(candidate)) return candidate;
      }
    }
    return null;
  }

  /** Resolve a library name, retrieving through the transport
   *  when nothing is local: the local rule runs first, in
   *  full; only when it misses everywhere are candidates
   *  retrieved, in the same candidate order — a retrieval is
   *  requested under the same relative layout (the candidate's
   *  path below the root, appended to the base URL, by
   *  _libraryFetched). Returns the winning canonical path;
   *  throws naming every location tried when none yields the
   *  library. */
  async _resolveLibraryFetched(name, scope) {
    const local = this._resolveLibraryLocal(name, scope);
    if (local !== null) return local;
    const base = libraryCandidates(
      name, scope.searchDirs, scope.originDir, scope.pathBase);
    // The SIMD variant of a candidate is tried just ahead of
    // the candidate itself (see SIMD_VARIANT_FILES); a failed
    // retrieval falls through to the canonical file.
    const candidates = [];
    for (const candidate of base) {
      const baseName = candidate.slice(candidate.lastIndexOf('/') + 1);
      const variant = simdVariantFile(baseName);
      if (variant !== null) {
        const sibling = candidate.slice(0, candidate.lastIndexOf('/') + 1) + variant;
        if (!candidates.includes(sibling)) candidates.push(sibling);
      }
      if (!candidates.includes(candidate)) candidates.push(candidate);
    }
    let lastError = null;
    let invalidError = null;
    for (const candidate of candidates) {
      try {
        await this._libraryFetched(candidate);
        return candidate;
      } catch (err) {
        // A candidate that is present locally but invalid is
        // the informative failure: a later candidate's plain
        // retrieval error must not mask it.
        if (this._libraryErrors.has(candidate)) invalidError ??= err;
        else lastError = err;
      }
    }
    const chosen = invalidError ?? lastError;
    throw new TinycDylinkError(
      `tinyc: cannot find library "${name}" (searched: ` +
      `${candidates.join(', ')})` +
      (chosen ? `: ${chosen.message}` : ''));
  }

  /** Resolve a dlopen-style library name through the process
   *  search scope, retrieving where needed, and prefetch its
   *  whole needed closure. Returns the canonical path. */
  async _prefetchByName(name) {
    const canonical = await this._resolveLibraryFetched(name, this._processSearch());
    await this._prefetchClosure(canonical);
    return canonical;
  }

  /** Whether a library and its whole needed closure are
   *  available from local sources — the guest dlopen fast path
   *  in a threaded process (§9.1). */
  _closureLocal(canonical, seen = new Set()) {
    if (seen.has(canonical)) return true;
    seen.add(canonical);
    const lib = this._libraryLocal(canonical);
    if (!lib) return false;
    const scope = this._neededScope(lib, canonical);
    return lib.meta.needed.every((n) => {
      const dep = this._resolveLibraryLocal(n, scope);
      return dep !== null && this._closureLocal(dep, seen);
    });
  }

  /** A library, retrieving its manifest through the transport when
   *  no usable copy is local; a retrieval is written back into the
   *  virtual FS, best-effort — a failed write-back leaves the unit
   *  in the session memory cache instead (see _libraryLocal). */
  async _libraryFetched(canonical) {
    const local = this._libraryLocal(canonical);
    if (local) return local;
    const origin = canonical.startsWith('/sysroot/')
      ? canonical.slice('/sysroot/'.length)
      : canonical.replace(/^\//, '');
    const url = assetUrl(origin, this._baseUrl ?? undefined);
    let manifest;
    try {
      manifest = await this._transport.retrieveManifest(url, canonical);
    } catch (err) {
      const why = this._libraryErrors.get(canonical);
      if (why) {
        throw new TinycDylinkError(`${err.message} (the local copy is unusable: ${why})`);
      }
      throw err;
    }
    const lib = manifestToLibrary(manifest, canonical);
    lib.manifest = manifest;
    this._libraries.set(canonical, lib);
    this._libraryErrors.delete(canonical);
    if (this._tinyc) {
      // Write-back is best-effort; never a load failure. A unit
      // that lands is served from the virtual FS afterwards, so
      // no memory copy is kept; a unit whose write fails goes to
      // the session memory cache instead and resolves from
      // memory next time, until a retried write lands and
      // evicts it.
      const text = manifestEnvelopeText(canonical, manifest);
      try {
        this._tinyc.fs.addFileSync(canonical, text);
        this._libraryMemCache()?.delete(canonical);
      } catch {
        this._libraryMemCache()?.set(canonical, text);
      }
    }
    return lib;
  }

  /** Resolve the whole needed closure of a root library through
   *  _libraryFetched, so the synchronous load below never waits.
   *  Each needed name resolves through its declaring module's
   *  search directories (see _resolveLibraryFetched). */
  async _prefetchClosure(rootCanonical) {
    const seen = new Set();
    const walk = async (canonical) => {
      if (seen.has(canonical)) return;
      seen.add(canonical);
      const lib = await this._libraryFetched(canonical);
      const scope = this._neededScope(lib, canonical);
      for (const need of lib.meta.needed) {
        await walk(await this._resolveLibraryFetched(need, scope));
      }
    };
    await walk(rootCanonical);
  }

  // -- symbols --------------------------------------------------------

  _gotEntry(kind, name) {
    const key = `${kind}:${name}`;
    let e = this._got.get(key);
    if (!e) {
      e = {
        global: new WebAssembly.Global({ value: 'i32', mutable: true }, 0),
        filled: false,
        definer: null,
      };
      if (kind === 'func') e.global.value = this._stubSlot(name);
      this._got.set(key, e);
    }
    return e;
  }

  /** A table slot holding a wasm wrapper of a JS function (the
   *  table accepts only wasm functions), typed for the calls the
   *  process's modules make through it. */
  _jsFunctionSlot(fn, type) {
    const typeKey = `${type.params.join(',')}->${type.results.join(',')}`;
    let byType = this._wrapperSlots.get(fn);
    if (!byType) {
      byType = new Map();
      this._wrapperSlots.set(fn, byType);
    }
    let slot = byType.get(typeKey);
    if (slot === undefined) {
      slot = this._allocTableSlot(makeWrapperFunction(fn, type));
      byType.set(typeKey, slot);
    }
    return slot;
  }

  _stubSlot(name) {
    let slot = this._stubSlots.get(name);
    if (slot === undefined) {
      const trap = () => {
        throw new Error(`tinyc: call to unresolved function "${name}"`);
      };
      slot = this._jsFunctionSlot(trap, DEFAULT_CALL_TYPE);
      this._stubSlots.set(name, slot);
      if (this._slotDesc) {
        this._slotDesc.set(slot, {
          kind: 'stub', name,
          params: [...DEFAULT_CALL_TYPE.params],
          results: [...DEFAULT_CALL_TYPE.results],
        });
      }
    }
    return slot;
  }

  _shimSlot(name, fn, requester = null, isHost = false) {
    let slot = this._shimSlots.get(name);
    if (slot === undefined) {
      let type = requester?.importTypes?.get(`env.${name}`) ?? null;
      if (!type) {
        for (const rec of this._modules.values()) {
          type = rec.importTypes?.get(`env.${name}`) ?? null;
          if (type) break;
        }
      }
      const t = type ?? DEFAULT_CALL_TYPE;
      slot = this._jsFunctionSlot(fn, t);
      this._shimSlots.set(name, slot);
      if (this._slotDesc) {
        this._slotDesc.set(slot, {
          kind: isHost ? 'host' : 'shim', name,
          params: [...t.params], results: [...t.results],
        });
      }
    }
    return slot;
  }

  /** Fill a GOT entry from a definition, first-wins: an entry that
   *  already holds a definition keeps it. */
  _fillGot(kind, name, value, definer) {
    const e = this._gotEntry(kind, name);
    if (!e.filled) {
      e.global.value = value;
      e.filled = true;
      e.definer = definer;
    }
  }

  _registerGlobals(record) {
    for (const [name, e] of record.exports) {
      if (!this._globalSymbols.has(name)) {
        this._globalSymbols.set(name, {
          kind: e.kind, value: e.value, record, tls: e.tls ? 1 : 0,
        });
      }
    }
    record.global = true;
  }

  _withdrawGlobals(record) {
    for (const [name, e] of this._globalSymbols) {
      if (e.record === record) this._globalSymbols.delete(name);
    }
    for (const [name, e] of record.exports) {
      const entry = this._got.get(
        `${e.tls ? 'tls' : e.kind === 0 ? 'func' : 'mem'}:${name}`);
      if (entry && entry.definer === record) {
        entry.global.value = e.kind === 0 && !e.tls ? this._stubSlot(name) : 0;
        entry.filled = false;
        entry.definer = null;
      }
    }
    record.global = false;
  }

  /** Modules a requester has opened and not yet closed. */
  _openedBy(requester) {
    const out = [];
    for (const rec of this._modules.values()) {
      if ((rec.handleHolders.get(requester) ?? 0) > 0) out.push(rec);
    }
    return out;
  }

  /** A record's visibility closure (design §9.4): itself, its
   *  needed closure transitively, and — for a module loaded by a
   *  runtime dlopen — its requester's exports, the requester's
   *  closure and the modules the requester has open. */
  _closureRecords(record) {
    const out = [];
    const seen = new Set();
    const visit = (rec) => {
      if (!rec || seen.has(rec)) return;
      seen.add(rec);
      out.push(rec);
      for (const dep of rec.neededRecords) visit(dep);
      if (rec.scopeFrom) {
        visit(rec.scopeFrom);
        for (const dep of this._openedBy(rec.scopeFrom)) visit(dep);
      }
    };
    visit(record);
    return out;
  }

  _lookupClosure(name, record, includeSelf) {
    const records = this._closureRecords(record);
    for (const rec of records) {
      if (!includeSelf && rec === record) continue;
      const e = rec.exports.get(name);
      if (e) return { record: rec, entry: e };
    }
    return null;
  }

  /** The callable for a function symbol provided by a module:
   *  the exported function itself when the definer is
   *  instantiated, a call-time forwarding stub while it is still
   *  in flight (a dependency cycle). */
  _functionValue(record, name, requester) {
    const fn = record.instance?.exports?.[name];
    if (typeof fn === 'function') return fn;
    return (...args) => {
      const f = record.instance?.exports?.[name];
      if (typeof f !== 'function') {
        throw new Error(
          `tinyc: call to "${name}" of "${record.canonical}", which is ` +
          `not instantiated yet (imported by "${requester.canonical}")`);
      }
      return f(...args);
    };
  }

  // -- import assembly --------------------------------------------------

  _buildImports(record, wasmModule) {
    const imports = {};
    const provided = new Map();
    const put = (m, n, v) => {
      (imports[m] ??= {})[n] = v;
      provided.set(`${m}.${n}`, v);
    };
    for (const [name, fn] of Object.entries(this._wasi)) {
      put('wasi_snapshot_preview1', name, fn);
    }
    if (this._pthreadEnv && typeof this._pthreadEnv.sched_yield === 'function') {
      // The wasm backend emits sched_yield as a WASI import
      // (it is on the WASI name list), not an env import. In a
      // threaded process the yield must reach the scheduler,
      // so the WASI name is routed to the pthread shim too.
      put('wasi_snapshot_preview1', 'sched_yield',
        SIM_BLOCKING_SHIMS.has('sched_yield') && this._scheduler &&
        this._jspi
          ? new WebAssembly.Suspending(this._pthreadEnv.sched_yield)
          : this._pthreadEnv.sched_yield);
    }
    for (const [name, fn] of Object.entries(this._defaultEnv)) {
      // The transport shims that wait on the platform
      // (tinyc_xport_send/recv/poll/select) are async
      // functions; in a threaded simulated-tier process they
      // are supplied wrapped in WebAssembly.Suspending, like
      // the blocking pthread shims — the guest observes a
      // plain synchronous socket call. In the real tier the
      // workers' own copies forward through the net-request
      // channel to this context's shim set, so the transport
      // state stays the coordinator's.
      put('env', name, XPORT_ASYNC_SHIMS.has(name) && this._scheduler &&
        this._jspi ? new WebAssembly.Suspending(fn) : fn);
    }
    const dl = this._dlfcnFor(record);
    for (const [name, fn] of Object.entries(dl)) {
      // In a threaded simulated-tier process the guest dlopen
      // can suspend on a retrieval (§9.1): it is supplied
      // wrapped in WebAssembly.Suspending, like the blocking
      // pthread shims (§4.2).
      if (name === 'dlopen' && this._scheduler && this._jspi) {
        put('env', name, new WebAssembly.Suspending(fn));
      } else {
        put('env', name, fn);
      }
    }
    if (this._pthreadEnv) {
      for (const [name, fn] of Object.entries(this._pthreadEnv)) {
        put('env', name, SIM_BLOCKING_SHIMS.has(name) && this._scheduler &&
          this._jspi ? new WebAssembly.Suspending(fn) : fn);
      }
    }
    const ctx = createShimContext(this._holder, this._byteIO);
    // Provenance of the final binding, per "module.name" key:
    // a function supplied by a host layer (the package-global
    // registry, the instance's shims, the process's shims or
    // raw imports) exists only in this context. In the real
    // tier the workers classify it 'host' and reach it
    // through the §5.7 proxy; the package's own layers above
    // are 'shim' and exist in every worker.
    const hostFns = new Map();
    for (const layer of [globalShimRegistry, this._tinyc?._shims, this._shimsOption]) {
      if (!layer) continue;
      for (const [key, fn] of shimEntriesOf(layer)) {
        const { module: mn, name } = splitShimKey(key);
        const bound = (...a) => fn(ctx, ...a);
        put(mn, name, bound);
        hostFns.set(`${mn}.${name}`, bound);
      }
    }
    for (const [mn, fns] of Object.entries(this._importsOption ?? {})) {
      for (const [name, v] of Object.entries(fns)) {
        put(mn, name, v);
        if (typeof v === 'function') hostFns.set(`${mn}.${name}`, v);
        else hostFns.delete(`${mn}.${name}`);
      }
    }
    this._hostProvidedFns = hostFns;
    // Structural imports: process-owned, not overridable.
    put('env', 'memory', this.memory);
    put('env', '__indirect_function_table', this.table);
    put('env', '__memory_base',
      new WebAssembly.Global({ value: 'i32', mutable: false }, record.memoryBase));
    put('env', '__table_base',
      new WebAssembly.Global({ value: 'i32', mutable: false }, record.tableBase));
    // env.__tls_base, when the module imports it: a mutable
    // global the loader holds and sets to the executing
    // thread's TLS area for this module (§7.2). Its initial
    // value is the loading context's area, so init — which
    // runs on that context — sees the right area.
    const moduleImports = WebAssembly.Module.imports(wasmModule);
    // env.__stack_pointer, when the module imports it (clang
    // side modules do; the project's own modules carry their
    // stack pointer inside their own layout): the process's
    // one dylink stack global, over a stack region reserved
    // from the same frontier as module static regions. Calls
    // through it are the host's sequential calls and cross-
    // module calls on one call stack, which is the single
    // stack discipline the dylink model assumes.
    if (moduleImports.some((i) =>
      i.module === 'env' && i.name === '__stack_pointer' && i.kind === 'global')) {
      put('env', '__stack_pointer', this._dylinkStack().global);
    }
    if (moduleImports.some((i) =>
      i.module === 'env' && i.name === '__tls_base' && i.kind === 'global')) {
      const g = new WebAssembly.Global({ value: 'i32', mutable: true },
        record.meta.tlsSize > 0
          ? this._tlsAreaFor(this._actingTid(), record) : 0);
      record.tlsBaseGlobal = g;
      put('env', '__tls_base', g);
    }
    const unresolvedFunctions = [];
    const unresolvedGotMem = [];
    const unresolvedGotTls = [];
    const unresolvedOther = [];
    for (const imp of moduleImports) {
      const key = `${imp.module}.${imp.name}`;
      if (imp.kind === 'global' &&
          (imp.module === 'GOT.func' || imp.module === 'GOT.mem' ||
           imp.module === 'GOT.tls')) {
        const kind = imp.module === 'GOT.func' ? 'func'
          : imp.module === 'GOT.mem' ? 'mem' : 'tls';
        const entry = this._gotEntry(kind, imp.name);
        if (!entry.filled) {
          if (kind === 'tls') {
            const hit = this._resolveGotTls(imp.name, record);
            if (hit) this._fillGotTls(imp.name, hit.definer, hit.offset);
            else unresolvedGotTls.push(imp.name);
          } else {
            const hit = this._resolveGot(kind, imp.name, record, provided, hostFns);
            if (hit) this._fillGot(kind, imp.name, hit.value, hit.definer);
            else if (kind === 'mem') unresolvedGotMem.push(imp.name);
          }
        }
        put(imp.module, imp.name, entry.global);
        continue;
      }
      if (provided.has(key)) continue;
      if (imp.kind === 'function') {
        const g = this._globalSymbols.get(imp.name);
        if (g && g.kind === 0) {
          put(imp.module, imp.name, this._functionValue(g.record, imp.name, record));
          continue;
        }
        const hit = this._lookupClosure(imp.name, record, false);
        if (hit && hit.entry.kind === 0) {
          put(imp.module, imp.name, this._functionValue(hit.record, imp.name, record));
          continue;
        }
        // A mixed unit's wasm body may import a function its
        // own JS part provides: the merged module is one
        // namespace, so the import binds to the module itself,
        // through the same call-time forwarding a dependency
        // cycle uses (the JS part is bound after the wasm part
        // instantiates).
        const ownEntry = record.exports.get(imp.name);
        if (ownEntry && ownEntry.kind === 0 &&
            record.meta.exports.some(
              (e) => e.name === imp.name && e.origin === 'js')) {
          put(imp.module, imp.name, this._functionValue(record, imp.name, record));
          continue;
        }
        unresolvedFunctions.push(imp.name);
        // The stub goes into the import object only, never into
        // `provided`: that map records what the host and shim
        // layers supply, and GOT resolution reads it as a
        // provision source — a name nobody provides must stay
        // unprovided there, or a GOT.func reference to it (which
        // binds eagerly) would fill from the stub and the load
        // would wrongly succeed.
        (imports[imp.module] ??= {})[imp.name] = () => {
          throw new Error(
            `tinyc: call to unresolved function "${imp.name}" ` +
            `imported by "${record.canonical}"`);
        };
        continue;
      }
      unresolvedOther.push(key);
    }
    // GOT.func entries that static data initializers reference
    // bind eagerly, like GOT.mem: the module's init copies the
    // GOT value into a data slot, and a definition arriving later
    // updates the GOT global but can never repair the copy.  An
    // entry still unfilled here has no resolution source in this
    // load, so the load must fail naming the symbol instead of
    // baking a stub slot (or worse, the previous silent 0) into
    // the module's data.
    const unresolvedDataGotFunc = [];
    for (const name of record.meta.dataGotFunc ?? []) {
      const entry = this._got.get(`func:${name}`);
      if (!entry || !entry.filled) unresolvedDataGotFunc.push(name);
    }
    return { imports, unresolvedFunctions, unresolvedGotMem, unresolvedOther,
             unresolvedDataGotFunc, unresolvedGotTls };
  }

  /** A GOT value for a not-yet-filled entry, in the §5 order:
   *  shim layer (functions only), global table, requester closure. */
  _resolveGot(kind, name, record, provided, hostFns) {
    const wantKind = kind === 'func' ? 0 : 1;
    if (kind === 'func') {
      const shim = provided.get(`env.${name}`);
      if (typeof shim === 'function') {
        return {
          value: this._shimSlot(name, shim, record,
            hostFns?.has(`env.${name}`) ?? false),
          definer: 'shim',
        };
      }
    }
    const g = this._globalSymbols.get(name);
    if (g && g.kind === wantKind) return { value: g.value, definer: g.record };
    const hit = this._lookupClosure(name, record, false);
    if (hit && hit.entry.kind === wantKind) {
      return { value: hit.entry.value, definer: hit.record };
    }
    return null;
  }

  // -- the load procedure (design §9) -----------------------------------

  /** Load the sysroot's runtime library unit — the wasm form
   *  of the libtcc1 archive native targets link into every
   *  product — ahead of a module load, in the global scope.
   *  The compiler emits calls to its helpers for long long
   *  division and remainder, variable-count 64-bit shifts and
   *  the __builtin_* fallbacks; with the unit resident, ordinary
   *  code using them resolves like any library call.  A sysroot
   *  without the unit (an older staging) leaves those names to
   *  fail as unresolved, as they did before the unit existed. */
  _loadLibtcc1() {
    const canonical = '/sysroot/lib/libtcc1.tinyc.js';
    if (this._modules.has(canonical)) return;
    if (!this._libraryLocal(canonical)) return;
    this._loadModule(canonical, { flags: RTLD_GLOBAL });
  }

  /** Load a clang side module (see clangLibraryFromBytes for
   *  the form). The reference accounting is _loadModule's; the
   *  procedure is the form's own:
   *   - the needed walk runs first: this form carries no
   *     pre-instantiation export table to bind a dependency
   *     cycle against, so a cycle's data back edge fails by
   *     name in the dependent's own load, and a function back
   *     edge binds the call-time forwarding stub;
   *   - imports assemble through the same _buildImports as a
   *     unit's, plus the linker-provided stack bounds — then,
   *     unlike a unit load (which defers function resolution
   *     under RTLD_LAZY), every import the module declares
   *     must reconcile here: the import list is the module's
   *     whole contract with the host, and an unprovided name
   *     fails the load naming it, with no half-built instance;
   *   - exports register from the instance: a data export's
   *     global holds its offset in the module's own region, so
   *     its address is memoryBase + value; a function export's
   *     slot is the one its element segments gave it in the
   *     module's table span, or a fresh slot the loader assigns;
   *   - initialization is the form's own entry points:
   *     __wasm_apply_data_relocs when exported, then
   *     _initialize, or __wasm_call_ctors when there is no
   *     _initialize.
   *  A real-tier threaded process refuses the form by name:
   *  the tier's replica protocol is built on the unit
   *  revision's per-module stack metadata, which a foreign
   *  module does not carry. The simulated tier instantiates in
   *  this context, like an unthreaded process, and accepts it. */
  _loadClangModule(canonical, opts) {
    const flags = opts.flags ?? RTLD_LOCAL;
    const requester = opts.requester ?? null;
    const holderKey = opts.holderKey ?? null;
    const lib = opts.lib;
    const meta = lib.meta;
    if (this.threadTier === 'real') {
      throw new TinycDylinkError(
        `tinyc: cannot load "${canonical}" into a real-tier threaded ` +
        `process: a clang/wasi side module carries no per-thread ` +
        `stack metadata (threads design §3.3)`);
    }
    const record = {
      canonical, meta, lib,
      handle: this._nextHandle++,
      state: 'loading',
      memoryBase: 0, tableBase: 0,
      instance: null, wasmModule: null,
      exports: new Map(),
      neededRecords: [],
      handleHolders: new Map(),
      scopeFrom: opts.runtimeEdge ? requester : null,
      refcount: 1,
      global: false,
      isMain: Boolean(opts.isMain),
      tlsAreas: new Map(),
      stackRegions: new Map(),
      tlsBaseGlobal: null,
      clang: true,
    };
    if (holderKey !== null) record.handleHolders.set(holderKey, 1);
    this._modules.set(canonical, record);
    this._handles.set(record.handle, record);
    this._registerModuleName(record);
    try {
      const wasmModule = lib.wasmModule ?? new WebAssembly.Module(lib.bodyBytes);
      record.wasmModule = wasmModule;
      record.bodyBytes = lib.bodyBytes;
      record.importTypes = parseImportTypes(lib.bodyBytes);
      // Needed walk first (see the procedure note above). Each
      // name resolves through this module's own search
      // directories, as a unit's does; a name that resolves to
      // a unit loads by the unit path, a name that resolves to
      // another clang module recurses into this one.
      const childFlags = (flags & RTLD_NOW) ? RTLD_NOW : RTLD_LAZY;
      const scope = this._neededScope(lib, canonical);
      for (const need of meta.needed) {
        const depCanonical = this._resolveLibraryLocal(need, scope);
        if (depCanonical === null) {
          const searched = libraryCandidates(
            need, scope.searchDirs, scope.originDir, scope.pathBase);
          for (const cand of searched) {
            const why = this._libraryErrors.get(cand);
            if (why) {
              throw new TinycDylinkError(
                `tinyc: cannot load "${canonical}": its needed library ` +
                `"${need}" is present at ${cand} but invalid: ${why}`);
            }
          }
          throw new TinycDylinkError(
            `tinyc: cannot load "${canonical}": its needed library ` +
            `"${need}" is not present locally (searched: ` +
            `${searched.join(', ')}; a host loadModule call retrieves ` +
            `libraries from the base URL first)`);
        }
        const dep = this._loadModule(depCanonical, {
          flags: childFlags, requester: record,
        });
        record.neededRecords.push(dep);
      }
      record.memoryBase = this._reserveForModule(meta, false);
      record.tableBase = this._allocTable(meta.tableSize);
      const moduleImports = WebAssembly.Module.imports(wasmModule);
      // The linker-provided stack bounds, when the module
      // imports them: they name the dylink stack region (see
      // _dylinkStack), filled before import assembly so the
      // module's GOT.mem entries for them resolve as provided.
      if (moduleImports.some((i) =>
        (i.module === 'env' && i.name === '__stack_pointer') ||
        (i.module === 'GOT.mem' &&
          (i.name === '__stack_low' || i.name === '__stack_high')))) {
        const stack = this._dylinkStack();
        this._fillGot('mem', '__stack_low', stack.low, 'host');
        this._fillGot('mem', '__stack_high', stack.high, 'host');
      }
      // The WASI reconciliation, by name and ahead of assembly:
      // a wasi_snapshot_preview1 import the shim table does not
      // carry is a missing symbol of this module, reported in
      // its full module.name form (an emscripten-flavor import
      // surface fails the same way through the lists below).
      const missingWasi = [];
      for (const imp of moduleImports) {
        if (imp.module === 'wasi_snapshot_preview1' &&
            imp.kind === 'function' && !(imp.name in this._wasi)) {
          missingWasi.push(`wasi_snapshot_preview1.${imp.name}`);
        }
      }
      // The module's own exports, by kind: a GOT reference to
      // one of them (a PIC module takes the address of its own
      // exported variable through GOT.mem) is satisfied by
      // definition — the entry is filled from this module's
      // instance below, before its initialization runs — so it
      // is not an unresolved reference.
      const selfFuncs = new Set();
      const selfMems = new Set();
      for (const exp of WebAssembly.Module.exports(wasmModule)) {
        if (exp.kind === 'function') selfFuncs.add(exp.name);
        else if (exp.kind === 'global') selfMems.add(exp.name);
      }
      const { imports, unresolvedFunctions, unresolvedGotMem,
              unresolvedOther, unresolvedDataGotFunc, unresolvedGotTls } =
        this._buildImports(record, wasmModule);
      const problems = [];
      const quoted = (ns) => ns.map((n) => `"${n}"`).join(', ');
      if (missingWasi.length > 0) {
        problems.push(`unprovided WASI import(s) ${missingWasi.join(', ')}`);
      }
      if (unresolvedFunctions.length > 0) {
        problems.push(`unresolved function(s) ${quoted(unresolvedFunctions)}`);
      }
      const unfilledGotMem = unresolvedGotMem.filter((n) => !selfMems.has(n));
      if (unfilledGotMem.length > 0) {
        problems.push(
          `unresolved variable(s) ${quoted(unfilledGotMem)} ` +
          `(GOT.mem references bind eagerly)`);
      }
      // GOT.func imports assemble without an unresolved list
      // (a unit load binds them lazily through the stub slot);
      // here they reconcile like everything else: an entry
      // nobody filled and this module does not itself export
      // is a missing function of this module.
      const unfilledGotFunc = [];
      for (const imp of moduleImports) {
        if (imp.module !== 'GOT.func' || imp.kind !== 'global') continue;
        const entry = this._got.get(`func:${imp.name}`);
        if ((!entry || !entry.filled) && !selfFuncs.has(imp.name)) {
          unfilledGotFunc.push(imp.name);
        }
      }
      if (unfilledGotFunc.length > 0) {
        problems.push(
          `unresolved function(s) ${quoted(unfilledGotFunc)} ` +
          `(GOT.func references bind eagerly)`);
      }
      if (unresolvedGotTls.length > 0) {
        problems.push(
          `unresolved TLS variable(s) ${quoted(unresolvedGotTls)} ` +
          `(GOT.tls references bind eagerly)`);
      }
      if (unresolvedDataGotFunc.length > 0) {
        problems.push(
          `unresolved function(s) ${quoted(unresolvedDataGotFunc)} ` +
          `(GOT.func references from static data bind eagerly)`);
      }
      if (unresolvedOther.length > 0) {
        problems.push(`unsupported import(s) ${unresolvedOther.join(', ')}`);
      }
      if (problems.length > 0) {
        throw new TinycDylinkError(
          `tinyc: cannot load "${canonical}": ${problems.join('; ')}`);
      }
      let instance;
      try {
        instance = new WebAssembly.Instance(wasmModule, imports);
      } catch (err) {
        throw new TinycDylinkError(
          `tinyc: cannot instantiate "${canonical}": ${err.message}`);
      }
      record.instance = instance;
      // Register the exports from the instance (see the
      // procedure note above), filling the GOT and — under
      // RTLD_GLOBAL — the process's global symbol table, so
      // later modules bind this module's symbols exactly as
      // they bind a unit's.
      for (const exp of WebAssembly.Module.exports(wasmModule)) {
        if (exp.kind === 'function') {
          const fn = instance.exports[exp.name];
          if (typeof fn !== 'function') continue;
          let slot = -1;
          for (let s = record.tableBase;
               s < record.tableBase + meta.tableSize; s++) {
            if (this.table.get(s) === fn) { slot = s; break; }
          }
          if (slot < 0) slot = this._allocTableSlot(fn);
          record.exports.set(exp.name, { kind: 0, value: slot, tls: 0 });
          this._fillGot('func', exp.name, slot, record);
        } else if (exp.kind === 'global') {
          const g = instance.exports[exp.name];
          if (!g || typeof g.value !== 'number') continue;
          const value = record.memoryBase + g.value;
          record.exports.set(exp.name, { kind: 1, value, tls: 0 });
          this._fillGot('mem', exp.name, value, record);
        }
      }
      if ((flags & RTLD_GLOBAL) || record.isMain) {
        this._registerGlobals(record);
      }
      record.state = 'initializing';
      try {
        if (typeof instance.exports.__wasm_apply_data_relocs === 'function') {
          instance.exports.__wasm_apply_data_relocs();
        }
        if (typeof instance.exports._initialize === 'function') {
          instance.exports._initialize();
        } else if (typeof instance.exports.__wasm_call_ctors === 'function') {
          instance.exports.__wasm_call_ctors();
        }
      } catch (err) {
        throw new TinycDylinkError(
          `tinyc: initialization of "${canonical}" trapped: ${err.message}`);
      }
      record.state = 'loaded';
      this._loadOrder.push(record);
      this._afterModuleLoaded(record);
      return record;
    } catch (err) {
      this._rollbackLoad(record);
      throw err;
    }
  }

  /** Load (or re-reference) a module by canonical path.
   *  opts: { flags, requester, runtimeEdge, hostEdge, isMain, lib }.
   *  Reference accounting: the call itself is one reference — a
   *  needed edge, a dlopen handle reference, or the process's main
   *  reference. Throws TinycDylinkError on failure, with the
   *  partial load rolled back. */
  _loadModule(canonical, opts = {}) {
    const flags = opts.flags ?? RTLD_LOCAL;
    const requester = opts.requester ?? null;
    const holderKey = opts.runtimeEdge || opts.hostEdge
      ? (requester ?? 'host') : null;
    const existing = this._modules.get(canonical);
    if (existing) {
      existing.refcount++;
      if (holderKey !== null) {
        existing.handleHolders.set(
          holderKey, (existing.handleHolders.get(holderKey) ?? 0) + 1);
      }
      if ((flags & RTLD_GLOBAL) && !existing.global) {
        this._registerGlobals(existing);
      }
      return existing;
    }
    if (this._ended) {
      throw new TinycDylinkError('tinyc: the process has ended');
    }
    if (canonical !== '/sysroot/lib/libtcc1.tinyc.js') {
      // The runtime unit is resident process-wide once any
      // module can reach it: ahead of the main module, and
      // again ahead of a library load — a side module file
      // the load just retrieved may be the file that carries
      // the unit in with it.
      this._loadLibtcc1();
    }
    const lib = opts.lib ?? this._libraryLocal(canonical);
    if (lib && !this._libraries.has(canonical)) {
      this._libraries.set(canonical, lib);
    }
    if (!lib) {
      const why = this._libraryErrors.get(canonical);
      throw new TinycDylinkError(why
        ? `tinyc: cannot load "${canonical}": ${why}`
        : `tinyc: cannot load "${canonical}": not present locally ` +
          `(a host loadModule call retrieves it from the base URL first)`);
    }
    const meta = lib.meta;
    // The identity gate: a module's identity was decided at
    // link time (the flavor, and the dual bit -rdynamic
    // recorded) and is checked here, at the one load point
    // every role passes through. A pure library (flavor 2
    // without the dual bit) cannot be entered as a program;
    // a pure executable (flavor 1 without the dual bit)
    // cannot be loaded as a library. A dual-identity module
    // passes in both roles; loading one as a library runs
    // its initializers only — its main is entered only by
    // the run paths, never by a load.
    if (opts.isMain && meta.flavor === 2 && !meta.dual) {
      throw new TinycDylinkError(
        `tinyc: cannot run "${canonical}" as a program: the module ` +
        `is a pure library (linked -shared without -rdynamic), so ` +
        `its recorded identity does not allow being entered as an ` +
        `executable — load it as a library, or link it -rdynamic ` +
        `for a dual identity`);
    }
    if (!opts.isMain && meta.flavor === 1 && !meta.dual) {
      throw new TinycDylinkError(
        `tinyc: cannot load "${canonical}" as a library: the module ` +
        `is a pure executable (linked without -rdynamic), so its ` +
        `recorded identity does not allow being loaded as a ` +
        `library — run it as a program, or link it -rdynamic for ` +
        `a dual identity`);
    }
    if (lib.clang) {
      // A clang side module loads by its own procedure: the
      // form's export table exists only in the instantiated
      // module, so registration follows instantiation there.
      // The reference accounting above (an existing record,
      // the ended check, the libtcc1 preload for a main) is
      // shared with the unit path.
      return this._loadClangModule(canonical,
        { ...opts, lib, flags, requester, holderKey });
    }
    if (this._threaded && meta.kind !== 'js' && meta.stackSize === undefined) {
      // §3.3: a threaded process refuses a pre-revision module
      // — its active data segments make replica instantiation
      // unsafe. A non-threaded process accepts both forms.
      throw new TinycDylinkError(
        `tinyc: cannot load "${canonical}" into a threaded process: ` +
        `the module's metadata carries no stack_size; it predates ` +
        `the threaded module revision (threads design §3.3)`);
    }
    const record = {
      canonical, meta, lib,
      handle: this._nextHandle++,
      state: 'loading',
      memoryBase: 0, tableBase: 0,
      instance: null, wasmModule: null,
      exports: new Map(),
      neededRecords: [],
      handleHolders: new Map(),
      scopeFrom: opts.runtimeEdge ? requester : null,
      refcount: 1,
      global: false,
      isMain: Boolean(opts.isMain),
      tlsAreas: new Map(),      // thread id -> TLS area address
      stackRegions: new Map(),  // thread id -> stack region base
      tlsBaseGlobal: null,      // the env.__tls_base global, if imported
    };
    if (holderKey !== null) record.handleHolders.set(holderKey, 1);
    this._modules.set(canonical, record);
    this._handles.set(record.handle, record);
    this._registerModuleName(record);
    try {
      // Allocate and register exports before the needed walk, so a
      // dependency cycle binds against them (design §9.3).
      record.memoryBase = this._reserveForModule(meta, record.isMain);
      record.tableBase = this._allocTable(meta.tableSize);
      for (const e of meta.exports) {
        if (record.exports.has(e.name)) continue;
        // A TLS export's recorded value is its offset in the
        // definer's TLS span, not a memory address (§7.2); the
        // address is per-thread and computed at lookup time.
        const value = e.kind === 0
          ? record.tableBase + e.value
          : e.tls ? e.value : record.memoryBase + e.value;
        record.exports.set(e.name, { kind: e.kind, value, tls: e.tls ? 1 : 0 });
      }
      for (const [name, e] of record.exports) {
        if (e.tls) this._fillGotTls(name, record, e.value);
        else this._fillGot(e.kind === 0 ? 'func' : 'mem', name, e.value, record);
      }
      if ((flags & RTLD_GLOBAL) || record.isMain) this._registerGlobals(record);
      // Needed walk: depth-first; LAZY/NOW propagate, GLOBAL does not.
      // Each name resolves through this module's own search
      // directories (see _neededScope); the load itself is
      // synchronous, so an unresolvable name fails here, naming
      // every location searched.
      const childFlags = (flags & RTLD_NOW) ? RTLD_NOW : RTLD_LAZY;
      const scope = this._neededScope(lib, canonical);
      for (const need of meta.needed) {
        const depCanonical = this._resolveLibraryLocal(need, scope);
        if (depCanonical === null) {
          const searched = libraryCandidates(
            need, scope.searchDirs, scope.originDir, scope.pathBase);
          // A candidate that is present but invalid (its parse
          // error is on record) is a different failure from one
          // that is absent: name it, so a malformed library is
          // not reported as a missing one.
          for (const cand of searched) {
            const why = this._libraryErrors.get(cand);
            if (why) {
              throw new TinycDylinkError(
                `tinyc: cannot load "${canonical}": its needed library ` +
                `"${need}" is present at ${cand} but invalid: ${why}`);
            }
          }
          throw new TinycDylinkError(
            `tinyc: cannot load "${canonical}": its needed library ` +
            `"${need}" is not present locally (searched: ` +
            `${searched.join(', ')}; a host loadModule call retrieves ` +
            `libraries from the base URL first)`);
        }
        const dep = this._loadModule(depCanonical, {
          flags: childFlags, requester: record,
        });
        record.neededRecords.push(dep);
      }
      // Instantiate. A wasm-kind unit instantiates its body; a
      // js-kind unit evaluates its implementation; a mixed unit
      // does both and merges the two export sets into one module
      // record (a name provided by both was already refused by
      // the manifest check). In a real-tier (shared-memory)
      // process the module's memory import declaration is
      // widened to shared first (see patchSharedMemoryImport);
      // the widened bytes are also what the tier's workers are
      // booted with, so every replica compiles the same form.
      let instance = null;
      if (meta.kind !== 'js') {
        const bodyBytes = this.threadTier === 'real'
          ? patchSharedMemoryImport(lib.bodyBytes) : lib.bodyBytes;
        record.bodyBytes = bodyBytes;
        const wasmModule = this.threadTier === 'real'
          ? new WebAssembly.Module(bodyBytes)
          : (lib.wasmModule ?? new WebAssembly.Module(bodyBytes));
        record.wasmModule = wasmModule;
        record.importTypes = parseImportTypes(bodyBytes);
        const { imports, unresolvedFunctions, unresolvedGotMem, unresolvedOther,
                unresolvedDataGotFunc, unresolvedGotTls } =
          this._buildImports(record, wasmModule);
        if (unresolvedGotMem.length > 0) {
          throw new TinycDylinkError(
            `tinyc: cannot load "${canonical}": unresolved variable(s) ` +
            `${unresolvedGotMem.map((n) => `"${n}"`).join(', ')} ` +
            `(GOT.mem references bind eagerly)`);
        }
        if (unresolvedGotTls.length > 0) {
          throw new TinycDylinkError(
            `tinyc: cannot load "${canonical}": unresolved TLS variable(s) ` +
            `${unresolvedGotTls.map((n) => `"${n}"`).join(', ')} ` +
            `(GOT.tls references bind eagerly)`);
        }
        if (unresolvedDataGotFunc.length > 0) {
          throw new TinycDylinkError(
            `tinyc: cannot load "${canonical}": unresolved function(s) ` +
            `${unresolvedDataGotFunc.map((n) => `"${n}"`).join(', ')} ` +
            `(GOT.func references from static data bind eagerly)`);
        }
        if ((flags & RTLD_NOW) && unresolvedFunctions.length > 0) {
          throw new TinycDylinkError(
            `tinyc: cannot load "${canonical}": unresolved function(s) ` +
            `${unresolvedFunctions.map((n) => `"${n}"`).join(', ')} under RTLD_NOW`);
        }
        if (unresolvedOther.length > 0) {
          throw new TinycDylinkError(
            `tinyc: cannot load "${canonical}": unsupported import(s) ` +
            unresolvedOther.join(', '));
        }
        try {
          instance = new WebAssembly.Instance(wasmModule, imports);
        } catch (err) {
          throw new TinycDylinkError(
            `tinyc: cannot instantiate "${canonical}": ${err.message}`);
        }
        record.instance = instance;
      } else {
        record.bodyBytes = lib.bodyBytes;
        record.importTypes = new Map();
      }
      if (meta.kind !== 'wasm') {
        const jsExports = this._instantiateJsPart(record, instance);
        record.instance = instance
          ? { exports: { ...instance.exports, ...jsExports } }
          : { exports: {
              ...jsExports,
              __tinyc_dylink_init: () => 0,
              __tinyc_dylink_fini: () => {},
            } };
        instance = record.instance;
      }
      if (typeof instance.exports.__tinyc_dylink_init !== 'function' ||
          typeof instance.exports.__tinyc_dylink_fini !== 'function') {
        throw new TinycDylinkError(
          `tinyc: module "${canonical}" does not export ` +
          `__tinyc_dylink_init/__tinyc_dylink_fini; it is not a loadable dylink module`);
      }
      if (this._threaded && meta.kind !== 'js' &&
          typeof instance.exports.__tinyc_dylink_swap_sp !== 'function') {
        throw new TinycDylinkError(
          `tinyc: module "${canonical}" does not export ` +
          `__tinyc_dylink_swap_sp; a threaded process requires it ` +
          `(threads design §3.1)`);
      }
      // Initialize (post-order: dependencies are loaded by now).
      // In the real thread tier the coordinator's instance is a
      // replica that never runs program code (§5.1): init is
      // deferred to the §5.4 protocol — the primary context
      // runs it once every context holds its replica.
      if (this.threadTier === 'real') {
        record.state = 'instantiated';
        this._loadOrder.push(record);
        this._afterModuleLoaded(record);
        return record;
      }
      this._initRecord(record);
      this._loadOrder.push(record);
      this._afterModuleLoaded(record);
      return record;
    } catch (err) {
      this._rollbackLoad(record);
      throw err;
    }
  }

  /** Evaluate a js-kind (or the JS part of a mixed) module's
   *  implementation in this context and bind its exports:
   *  each declared JS export is wrapped per the shim convention
   *  (fn(ctx, ...cArgs)), typed by its declared signature through
   *  makeWrapperFunction, and placed in the process table at the
   *  module's slot, so guest code can call it and take its
   *  address like any wasm function. An export declared async is
   *  Suspending-wrapped where the context has JSPI (the sim tier
   *  runs it through the promising entries); without JSPI the
   *  wrapper refuses by name when called — in the real tier the
   *  coordinator's copy is never called, the workers' replicas
   *  run the implementation through their own net channel.
   *  Returns the wrapped export set for the merged instance. */
  _instantiateJsPart(record, wasmInstance) {
    const meta = record.meta;
    let raw;
    try {
      raw = evaluateJsModule(meta.sourceText, record.canonical);
    } catch (err) {
      throw new TinycDylinkError(
        `tinyc: cannot load "${record.canonical}": its JS ` +
        `implementation failed to evaluate: ${err.message}`);
    }
    const ctx = this._jsModuleCtx(record);
    const out = {};
    for (const e of meta.exports) {
      if (e.origin !== 'js') continue;
      const fn = raw[e.name];
      if (typeof fn !== 'function') {
        throw new TinycDylinkError(
          `tinyc: cannot load "${record.canonical}": its JS ` +
          `implementation does not provide the declared export ` +
          `"${e.name}"`);
      }
      let bound = (...args) => fn(ctx, ...args);
      if (e.async) {
        if (typeof WebAssembly.Suspending === 'function') {
          bound = new WebAssembly.Suspending(bound);
        } else {
          const name = e.name, canonical = record.canonical;
          bound = () => {
            throw new TinycDylinkError(
              `tinyc: "${name}" of "${canonical}" is an asynchronous ` +
              `export; this context has no JSPI (WebAssembly.Suspending) ` +
              `to run it`);
          };
        }
      }
      const wrapped = makeWrapperFunction(bound, e.sig);
      this.table.set(record.tableBase + e.value, wrapped);
      out[e.name] = wrapped;
    }
    return out;
  }

  /** The ctx a JS implementation runs against in this context:
   *  the shim context (memory access, C string helpers, io) plus
   *  the process allocator (alloc/free — library state lives in
   *  the shared guest memory, so it is the same state in every
   *  context), callExport (invoke a function export of this
   *  module or of the global symbol table by name, through the
   *  process table), and the net services (fetch / WebSocket
   *  through the platform; async — the exports that use them are
   *  declared async). One ctx per module record per context. */
  _jsModuleCtx(record) {
    if (record.jsCtx) return record.jsCtx;
    const ctx = createShimContext(this._holder, this._byteIO);
    const env = this._defaultEnv;
    ctx.alloc = (n) => env.malloc(n | 0);
    ctx.free = (p) => { env.free(p | 0); };
    ctx.callExport = (name, ...args) => {
      const entry = record.exports.get(name) ?? this._globalSymbols.get(name);
      if (!entry || entry.kind !== 0) {
        throw new Error(
          `tinyc: JS module "${record.canonical}": no function ` +
          `export named "${name}" to call`);
      }
      const fn = this.table.get(entry.value);
      if (typeof fn !== 'function') {
        throw new Error(
          `tinyc: JS module "${record.canonical}": the export ` +
          `"${name}" has no callable in the process table`);
      }
      return fn(...args);
    };
    // Call a guest function by its address (a process-table
    // index) — the callback-pointer shape (qsort comparators,
    // curl write callbacks, ...).
    ctx.callFunction = (ptr, ...args) => {
      const fn = this.table.get(ptr | 0);
      if (typeof fn !== 'function') {
        throw new Error(
          `tinyc: JS module "${record.canonical}": no function ` +
          `at table index ${ptr} to call`);
      }
      return fn(...args);
    };
    ctx.net = this._netServicesFor(ctx);
    record.jsCtx = ctx;
    return ctx;
  }

  // ---- net services (fetch / WebSocket) for JS modules ----
  //
  // Response bodies and inbound WebSocket messages are held
  // host-side under numeric ids; a consumer copies body bytes
  // into the process memory explicitly (readBody) and receives
  // message bytes into a guest buffer (wsRecv). The same service
  // object backs this context's own JS modules (direct calls)
  // and, through the net-request protocol (_serveNetRequest),
  // the real tier's workers, whose JS replicas run the library
  // code locally and send only the transport operations here.

  /** The ctx.net surface for a JS module evaluated in this
   *  context. Async throughout: http/wsOpen/wsRecv return
   *  promises; the exports behind them are declared async. */
  _netServicesFor(ctx) {
    const host = this._netHost();
    return {
      isAsync: true,
      http: (desc) => host.http(desc),
      readBody: (transfer, dest, offset, len) =>
        host.readBodyInto(transfer, ctx.u8(), dest, offset, len),
      dropBody: (transfer) => { host.transfers.delete(transfer); },
      wsOpen: (url, protocols) => host.wsOpen(url, protocols),
      wsSend: (conn, ptr, len, binary) =>
        host.wsSend(conn, ctx.readBytes(ptr, len), binary),
      wsRecv: async (conn, dest, capacity) => {
        const r = await host.wsRecv(conn, capacity);
        if (r.received > 0) ctx.writeBytes(dest, r.bytes);
        return { received: r.received, binary: r.binary, fin: r.fin, remaining: r.remaining };
      },
      wsClose: (conn) => { host.wsClose(conn); },
    };
  }

  /** The per-process net host state: body transfers and live
   *  WebSocket connections, shared by every JS module and every
   *  worker channel of this process. */
  _netHost() {
    if (this._netHostState) return this._netHostState;
    const transfers = new Map();
    const conns = new Map();
    let nextId = 1;
    const host = {
      transfers,
      async http(desc) {
        const init = { method: desc.method || 'GET' };
        if (Array.isArray(desc.headers) && desc.headers.length > 0) {
          init.headers = desc.headers;
        }
        if (desc.body !== null && desc.body !== undefined) {
          init.body = base64ToBytes(desc.body);
        }
        if (desc.follow) init.redirect = 'follow';
        else init.redirect = 'manual';
        const res = await fetch(desc.url, init);
        const body = new Uint8Array(await res.arrayBuffer());
        const id = nextId++;
        transfers.set(id, body);
        const headers = [];
        res.headers.forEach((v, k) => headers.push([k, v]));
        return { status: res.status, headers, bodyLen: body.length, transfer: id };
      },
      readBodyInto(transfer, u8, dest, offset, len) {
        const body = transfers.get(transfer);
        if (!body) throw new Error(`tinyc: net: unknown body transfer ${transfer}`);
        const n = Math.max(0, Math.min(len, body.length - offset));
        u8.set(body.subarray(offset, offset + n), dest);
        return n;
      },
      /** Hold bytes as a body transfer, for a caller that
       *  already has them (the file-space read, op 9). */
      holdBody(bytes) {
        const id = nextId++;
        transfers.set(id, bytes);
        return id;
      },
      wsOpen(url, protocols) {
        return new Promise((resolve, reject) => {
          let ws;
          try {
            ws = new WebSocket(url, protocols && protocols.length ? protocols : undefined);
          } catch (err) {
            reject(err);
            return;
          }
          ws.binaryType = 'arraybuffer';
          const conn = {
            ws, queue: [], waiter: null, pending: null,
            closed: false, error: null,
          };
          const id = nextId++;
          conns.set(id, conn);
          ws.onmessage = (ev) => {
            const bytes = typeof ev.data === 'string'
              ? textEncoder.encode(ev.data)
              : new Uint8Array(ev.data);
            const item = { bytes, binary: typeof ev.data !== 'string' };
            if (conn.waiter) {
              const w = conn.waiter;
              conn.waiter = null;
              w(item);
            } else {
              conn.queue.push(item);
            }
          };
          ws.onclose = () => {
            conn.closed = true;
            if (conn.waiter) {
              const w = conn.waiter;
              conn.waiter = null;
              w(null);
            }
          };
          ws.onerror = () => {
            conn.error = new Error(`tinyc: net: WebSocket error for ${url}`);
            if (conn.waiter) {
              const w = conn.waiter;
              conn.waiter = null;
              w(null);
            }
          };
          ws.onopen = () => resolve(id);
        });
      },
      wsSend(id, bytes, binary) {
        const conn = conns.get(id);
        if (!conn || conn.closed) {
          throw new Error(`tinyc: net: WebSocket connection ${id} is not open`);
        }
        if (binary) conn.ws.send(bytes);
        else conn.ws.send(textDecoder.decode(bytes));
      },
      // Take up to `capacity` bytes of the next message (or of
      // the message currently being drained), waiting for one
      // if none is at hand. Resolves {received: 0, ...} when the
      // connection is closed and drained.
      async wsRecv(id, capacity) {
        const conn = conns.get(id);
        if (!conn) throw new Error(`tinyc: net: unknown WebSocket connection ${id}`);
        if (!conn.pending) {
          let item = conn.queue.shift();
          if (!item) {
            if (conn.closed) return { received: 0, binary: true, fin: true, remaining: 0 };
            item = await new Promise((resolve) => { conn.waiter = resolve; });
            if (!item) return { received: 0, binary: true, fin: true, remaining: 0 };
          }
          conn.pending = { bytes: item.bytes, binary: item.binary, offset: 0 };
        }
        const p = conn.pending;
        const n = Math.min(capacity, p.bytes.length - p.offset);
        const out = p.bytes.subarray(p.offset, p.offset + n);
        p.offset += n;
        const fin = p.offset >= p.bytes.length;
        const remaining = p.bytes.length - p.offset;
        if (fin) conn.pending = null;
        return { received: n, bytes: out, binary: p.binary, fin, remaining };
      },
      wsClose(id) {
        const conn = conns.get(id);
        if (!conn) return;
        conns.delete(id);
        try { conn.ws.close(); } catch { /* already closed */ }
      },
      conn(id) { return conns.get(id); },
    };
    this._netHostState = host;
    return host;
  }

  /** Serve one worker net request (real tier): the worker's JS
   *  replica sent a transport operation; it runs here, against
   *  the coordinator's net host, and the result descriptor is
   *  written back through shared memory. The protocol is the
   *  NET_* block in threads.mjs: the worker wrote a JSON
   *  descriptor (op-specific) and waits on the state word; body
   *  and message bytes move through the shared memory itself —
   *  wsSend's bytes are read from it, readBody's and wsRecv's
   *  bytes are written into it — only descriptors cross as JSON.
   *  A wsRecv with no message at hand completes when one
   *  arrives; the waiting worker services load tasks meanwhile,
   *  as it does in a host-proxy wait. */
  async _serveNetRequest(tid, msg) {
    const addr = msg.addr | 0;
    const u8 = () => new Uint8Array(this.memory.buffer);
    const i32 = () => new Int32Array(this.memory.buffer);
    const readJson = (ptr, len) =>
      // Copy before decoding: the memory is shared with the
      // workers, and TextDecoder refuses shared views.
      JSON.parse(textDecoder.decode(u8().slice(ptr, ptr + len)));
    const finish = (result) => {
      const bytes = textEncoder.encode(JSON.stringify(result));
      const ptr = this._defaultEnv.malloc(bytes.length || 1);
      u8().set(bytes, ptr);
      i32()[addr / 4 + 4] = ptr;
      i32()[addr / 4 + 5] = bytes.length;
      Atomics.store(i32(), addr / 4, 2);
      Atomics.notify(i32(), addr / 4);
    };
    try {
      const desc = readJson(i32()[addr / 4 + 2], i32()[addr / 4 + 3]);
      const op = i32()[addr / 4 + 1];
      const host = this._netHost();
      let result;
      if (op === 1) {            // http
        result = { ok: true, ...(await host.http(desc)) };
      } else if (op === 6) {     // readBody into shared memory
        const n = host.readBodyInto(desc.transfer, u8(), desc.dest, desc.offset, desc.len);
        result = { ok: true, written: n };
      } else if (op === 7) {     // dropBody
        host.transfers.delete(desc.transfer);
        result = { ok: true };
      } else if (op === 2) {     // wsOpen
        result = { ok: true, conn: await host.wsOpen(desc.url, desc.protocols) };
      } else if (op === 3) {     // wsSend: bytes in shared memory
        host.wsSend(desc.conn,
          u8().slice(desc.ptr, desc.ptr + desc.len), desc.binary);
        result = { ok: true };
      } else if (op === 4) {     // wsRecv into shared memory
        const r = await host.wsRecv(desc.conn, desc.capacity);
        if (r.received > 0) u8().set(r.bytes, desc.dest);
        result = { ok: true, received: r.received, binary: r.binary, fin: r.fin, remaining: r.remaining };
      } else if (op === 5) {     // wsClose
        host.wsClose(desc.conn);
        result = { ok: true };
      } else if (op === 8) {     // transport shim call
        // A worker replica of a wasm side unit called a
        // tinyc_xport_* shim: the call runs here, against this
        // context's shim set (the process's one transport
        // state), with the worker's plain scalar arguments —
        // pointers name the shared memory both sides read.
        const name = desc.name;
        const fn = typeof name === 'string' && name.startsWith('tinyc_xport_')
          ? this._defaultEnv[name] : null;
        if (typeof fn !== 'function') {
          throw new Error(`tinyc: net: unknown transport shim "${name}"`);
        }
        result = {
          ok: true,
          ret: await fn(...(desc.args ?? [])),
          errno: this._defaultErrno.get(),
          h_errno: this._defaultHErrno.get(),
        };
      } else if (op === 9) {     // stdio file space
        result = this._serveFsRequest(desc, u8());
      } else {
        result = { ok: false, error: `tinyc: net: unknown op ${op}` };
      }
      finish(result);
    } catch (err) {
      finish({ ok: false, error: String(err?.message ?? err) });
    }
  }

  /** One stdio-file operation from a thread worker (net-request
   *  op 9). The process's file space lives with the coordinator
   *  — the transport state's arrangement, applied to files — so
   *  a file one thread writes is the file the others read. A
   *  read hands its bytes back as a body transfer (pulled with
   *  ops 6/7); a write arrives in shared-memory chunks under a
   *  write id and commits whole at writeEnd, the shim layer's
   *  write-through granularity. */
  _serveFsRequest(desc, u8) {
    const store = this._processFileSystem;
    switch (desc.fs) {
      case 'read': {
        const bytes = store.read(desc.path);
        if (bytes === null || bytes === undefined) {
          return { ok: true, missing: true };
        }
        const transfer = this._netHost().holdBody(bytes.slice());
        return { ok: true, transfer, bodyLen: bytes.length };
      }
      case 'writeBegin': {
        const id = this._nextFsWrite++;
        this._fsWrites.set(id, { path: desc.path, chunks: [] });
        return { ok: true, writeId: id };
      }
      case 'writeChunk': {
        const w = this._fsWrites.get(desc.writeId);
        if (!w) throw new Error(`tinyc: fs: unknown write ${desc.writeId}`);
        w.chunks.push(u8.slice(desc.ptr, desc.ptr + desc.len));
        return { ok: true };
      }
      case 'writeEnd': {
        const w = this._fsWrites.get(desc.writeId);
        if (!w) throw new Error(`tinyc: fs: unknown write ${desc.writeId}`);
        this._fsWrites.delete(desc.writeId);
        const total = w.chunks.reduce((n, c) => n + c.length, 0);
        const bytes = new Uint8Array(total);
        let off = 0;
        for (const c of w.chunks) { bytes.set(c, off); off += c.length; }
        store.write(w.path, bytes);
        return { ok: true };
      }
      case 'writeAbort':
        this._fsWrites.delete(desc.writeId);
        return { ok: true };
      case 'remove':
        return { ok: true, removed: !!store.remove(desc.path) };
      case 'list': {
        const names = typeof store.list === 'function'
          ? store.list(desc.path) : null;
        return { ok: true, names: names ?? null };
      }
      default:
        throw new Error(`tinyc: fs: unknown operation ${desc.fs}`);
    }
  }

  /** Run a record's init on this context's instance — the
   *  single-context path, and the coordinator's replica for a
   *  host-initiated load in the real tier (§5.4). */
  _initRecord(record) {
    record.state = 'initializing';
    let rc;
    try {
      rc = record.instance.exports.__tinyc_dylink_init(record.handle);
    } catch (err) {
      throw new TinycDylinkError(
        `tinyc: initialization of "${record.canonical}" trapped: ${err.message}`);
    }
    if (rc !== 0) {
      throw new TinycDylinkError(
        `tinyc: initialization of "${record.canonical}" failed: ` +
        `its DllMain returned FALSE`);
    }
    record.state = 'loaded';
  }

  /** Per-(thread, module) state for a freshly loaded module
   *  (threads design §3.1, §7.2): TLS areas for every live
   *  thread (the module-load side of the later-of-two-events
   *  rule), stack regions for live created threads, and the
   *  __tls_base installation for the current context. In a
   *  non-threaded process the same machinery runs with the
   *  single thread. */
  _afterModuleLoaded(record) {
    const meta = record.meta;
    const tids = this._scheduler ? [...this._scheduler.threads.keys()] : [1];
    if (meta.tlsSize > 0) {
      for (const tid of tids) this._tlsAreaFor(tid, record);
      if (record.tlsBaseGlobal) {
        const area = record.tlsAreas.get(this._actingTid());
        if (area !== undefined) record.tlsBaseGlobal.value = area;
      }
    }
    if (!this._scheduler) return;
    for (const tid of tids) {
      if (tid !== 1 && meta.stackSize !== undefined) {
        this._stackRegionFor(tid, record);
      }
    }
    // If a created thread performed this load, init ran on its
    // step and installed the module's baked stack top — the
    // span that is the main thread's. Swap in the loading
    // thread's own region top and record the baked top as the
    // main thread's saved value.
    const owner = this._scheduler.contextOwner;
    if (owner && owner.id !== 1 && meta.stackSize !== undefined &&
        !owner.savedSp.has(record)) {
      const swap = record.instance?.exports?.__tinyc_dylink_swap_sp;
      if (typeof swap === 'function') {
        const top = this._stackRegionFor(owner.id, record) + meta.stackSize;
        const baked = swap(top);
        this._scheduler.mainThread.savedSp.set(record, baked);
        owner.savedSp.set(record, top);
      }
    }
    this._refreshGotTls(this._actingTid());
  }

  /** Fill a GOT.tls entry from a TLS definition, first-wins.
   *  The entry records the definer and the span offset; its
   *  global's value is the acting thread's address and is
   *  refreshed at every context install (§7.2). */
  _fillGotTls(name, definer, offset) {
    const e = this._gotEntry('tls', name);
    if (!e.filled) {
      e.filled = true;
      e.definer = definer;
      e.offset = offset;
      e.global.value = this._tlsAreaFor(this._actingTid(), definer) + offset;
    }
  }

  /** A GOT.tls resolution: the global table, then the
   *  requester's closure — TLS entries only. */
  _resolveGotTls(name, record) {
    const g = this._globalSymbols.get(name);
    if (g && g.tls) return { definer: g.record, offset: g.value };
    const hit = this._lookupClosure(name, record, false);
    if (hit && hit.entry.tls) {
      return { definer: hit.record, offset: hit.entry.value };
    }
    return null;
  }

  /** Register a freshly loaded module under its unit file
   *  name — the file-name part of its canonical path, whatever
   *  spelling or location it was loaded through — so later
   *  name lookups find it by name (see _resolveLibraryLocal).
   *  First loaded wins: a name already registered is not
   *  taken over by a later module with the same file name
   *  (that module is still reachable by its canonical path). */
  _registerModuleName(record) {
    const base = record.canonical.slice(record.canonical.lastIndexOf('/') + 1);
    if (!this._modulesByName.has(base)) {
      this._modulesByName.set(base, record);
    }
  }

  _unregisterModuleName(record) {
    const base = record.canonical.slice(record.canonical.lastIndexOf('/') + 1);
    if (this._modulesByName.get(base) === record) {
      this._modulesByName.delete(base);
    }
  }

  /** Undo a failed load: release the references the record took,
   *  withdraw its registrations, discard the record. Its memory
   *  region and table slots are retired, never reused. */
  _rollbackLoad(record) {
    const deps = record.neededRecords;
    record.neededRecords = [];
    for (let i = deps.length - 1; i >= 0; i--) this._releaseRef(deps[i]);
    this._withdrawGlobals(record);
    this._modules.delete(record.canonical);
    this._unregisterModuleName(record);
    this._handles.delete(record.handle);
    record.state = 'discarded';
  }

  _releaseRef(record) {
    record.refcount--;
    if (record.refcount > 0 || record.isMain) return;
    this._closeModule(record);
  }

  /** Close a module whose count reached zero (design §8/§9.5):
   *  finalize, withdraw its symbols, then release its own
   *  references — needed edges in reverse order, then the modules
   *  it had opened. The instance and its regions persist. */
  _closeModule(record) {
    if (record.state === 'loaded') {
      record.state = 'closed';
      try {
        // A clang side module exports no finalizer; its close
        // is the same bookkeeping as a unit's, without the call.
        const fini = record.instance.exports.__tinyc_dylink_fini;
        if (typeof fini === 'function') fini(record.handle, 0);
      } catch (err) {
        this._setDlerror(
          `tinyc: finalizer of "${record.canonical}" trapped: ${err.message}`);
      }
    }
    this._withdrawGlobals(record);
    this._modules.delete(record.canonical);
    this._unregisterModuleName(record);
    this._handles.delete(record.handle);
    const li = this._loadOrder.indexOf(record);
    if (li >= 0) this._loadOrder.splice(li, 1);
    const deps = record.neededRecords;
    record.neededRecords = [];
    for (let i = deps.length - 1; i >= 0; i--) this._releaseRef(deps[i]);
    for (const dep of this._openedBy(record)) {
      const n = dep.handleHolders.get(record) ?? 0;
      dep.handleHolders.delete(record);
      for (let i = 0; i < n; i++) this._releaseRef(dep);
    }
  }

  // -- dlfcn --------------------------------------------------------------

  _dlsym(handle, name) {
    const tid = this._actingTid();
    if (!handle) {
      const g = this._globalSymbols.get(name);
      if (g) return this._symbolAddress(g, tid);
      this._setDlerror(
        `tinyc: dlsym: symbol "${name}" not found in the global scope`);
      return 0;
    }
    const record = this._handles.get(handle);
    if (!record) {
      this._setDlerror(`tinyc: dlsym: unknown handle ${handle}`);
      return 0;
    }
    const own = record.exports.get(name);
    if (own) return this._symbolAddress({ ...own, record }, tid);
    const hit = this._lookupClosure(name, record, false);
    if (hit) return this._symbolAddress({ ...hit.entry, record: hit.record }, tid);
    this._setDlerror(
      `tinyc: dlsym: symbol "${name}" not found in "${record.canonical}" ` +
      `or its dependency closure`);
    return 0;
  }

  _consumeHolder(record, requester) {
    const holders = record.handleHolders;
    const key = requester ?? 'host';
    if ((holders.get(key) ?? 0) > 0) {
      const n = holders.get(key) - 1;
      if (n === 0) holders.delete(key); else holders.set(key, n);
      return true;
    }
    // A close of a handle another module opened consumes that
    // reference; handles are process-wide.
    for (const [k, n] of holders) {
      if (n > 0) {
        if (n === 1) holders.delete(k); else holders.set(k, n - 1);
        return true;
      }
    }
    return false;
  }

  _dlclose(handle, requester) {
    const record = this._handles.get(handle);
    if (!record) {
      this._setDlerror(`tinyc: dlclose: unknown handle ${handle}`);
      return -1;
    }
    if (record.isMain) {
      // Accepted and counted, but a main module's close takes no
      // effect while the process runs (design §8).
      this._consumeHolder(record, requester);
      return 0;
    }
    if (!this._consumeHolder(record, requester)) {
      this._setDlerror(
        `tinyc: dlclose: handle ${handle} ("${record.canonical}") has ` +
        `no outstanding dlopen reference`);
      return -1;
    }
    this._releaseRef(record);
    return 0;
  }

  /** The dlfcn shim set for one requesting module: its dlopen
   *  calls carry the requester for scoping and edge accounting. */
  _dlfcnFor(requester) {
    const proc = this;
    return {
      dlopen(pathPtr, flags) {
        flags = flags | 0;
        if (pathPtr === 0) {
          if (proc._main) return proc._main.handle;
          proc._setDlerror('tinyc: dlopen(NULL): the process has no main module');
          return 0;
        }
        const bad = flags & ~RTLD_KNOWN;
        if (bad) {
          proc._setDlerror(
            `tinyc: dlopen: unsupported flag bit(s) 0x${(bad >>> 0).toString(16)}`);
          return 0;
        }
        const path = proc._readCString(pathPtr);
        // dlopen takes a library *name*, never a path: a path
        // spelling would bypass the search policy the main
        // module's manifest declares, so it fails by name
        // instead of resolving somewhere unsearched. (A linked
        // import library makes the opposite choice for the
        // opposite situation — it *records* a dependency by
        // name in the product's needed list, the way a linker
        // records a soname.)
        if (path.includes('/')) {
          proc._setDlerror(
            `tinyc: dlopen: "${path}": dlopen takes a library name, ` +
            `not a path — where a name is found is decided by the ` +
            `main module's manifest search_dirs`);
          return 0;
        }
        // A bare name is searched through the process's search
        // scope — the main module's manifest search_dirs,
        // $ORIGIN at the main module's directory — under the
        // same name-resolution rule as needed entries (see
        // _processSearch and libraryCandidates).
        const scope = proc._processSearch();
        let canonical;
        try {
          canonical = proc._resolveLibraryLocal(path, scope);
        } catch (err) {
          proc._setDlerror(err.message);
          return 0;
        }
        const load = () => {
          if (canonical === null) {
            const searched = libraryCandidates(
              path, scope.searchDirs, scope.originDir, scope.pathBase);
            throw new TinycDylinkError(
              `tinyc: dlopen: "${path}" is not present locally ` +
              `(searched: ${searched.join(', ')})`);
          }
          return proc._loadModule(canonical, {
            flags, requester, runtimeEdge: true,
          });
        };
        if (proc._scheduler &&
            (canonical === null || !proc._closureLocal(canonical))) {
          // Threaded, simulated tier (§9.1): the closure is not
          // local, so park the calling thread on the retrieval —
          // other threads rotate meanwhile — and complete the
          // load synchronously once the closure is local. In
          // the real tier the guest dlopen is a coordination
          // operation (§5.4), not this path.
          if (!proc._jspi) {
            throw new Error(
              `tinyc: dlopen: loading "${path}" requires a ` +
              `retrieval, which suspends the calling thread; that ` +
              `needs WebAssembly.promising (JSPI), which this ` +
              `engine does not provide (threads design §4.2)`);
          }
          const thread = proc._scheduler.actingThread();
          // The park promise's own resolution value is the
          // scheduler's wake marker, not the retrieval's
          // result — the resolved canonical travels through
          // this closure variable instead.
          let resolvedCanonical = canonical;
          return proc._scheduler.parkOnHost(thread, async () => {
            if (resolvedCanonical === null) {
              resolvedCanonical = await proc._prefetchByName(path);
            } else {
              await proc._prefetchClosure(resolvedCanonical);
            }
          }).then(() => {
            try {
              canonical = resolvedCanonical;
              return load().handle;
            } catch (err) {
              proc._setDlerror(err.message);
              return 0;
            }
          });
        }
        try {
          return load().handle;
        } catch (err) {
          proc._setDlerror(err.message);
          return 0;
        }
      },
      dlsym(handle, namePtr) {
        return proc._dlsym(handle | 0, proc._readCString(namePtr));
      },
      dlclose(handle) {
        return proc._dlclose(handle | 0, requester);
      },
      dlerror() {
        return proc._takeDlerrorPtr();
      },
    };
  }

  // -- host surface -------------------------------------------------------

  /** Load a library and its whole needed closure, retrieving
   *  manifests through the transport where no usable copy is
   *  local. Returns the module's handle. The host names the
   *  unit explicitly: a path spelling is taken as the unit's
   *  canonical location (the host is the placement authority),
   *  while a bare name is searched — and retrieved — through
   *  the process's search scope, like a needed entry. */
  async loadModule(path, flags = RTLD_LOCAL) {
    if (this._ended) throw new TinycDylinkError('tinyc: the process has ended');
    let canonical;
    if (typeof path === 'string' && path.includes('/')) {
      canonical = canonicalModulePath(path, '/sysroot');
      await this._prefetchClosure(canonical);
    } else {
      canonical = await this._prefetchByName(path);
    }
    if (this._scheduler && this._scheduler.drivingRun &&
        !this._scheduler.hostDriving) {
      // A load's init runs guest code; mid-run it goes through
      // the rotation as a host operation (§4.1).
      return this._scheduler.enqueueHostOp(() => {
        return this._loadModule(canonical, { flags, hostEdge: true }).handle;
      });
    }
    if (this.threadTier === 'real') {
      // The §5.4 protocol with the coordinator as initiator:
      // replicas everywhere first, then init here.
      this._realSetup();
      const before = this._loadOrder.length;
      const rec = this._loadModule(canonical, { flags, hostEdge: true });
      const delta = this._loadOrder.slice(before);
      if (delta.length > 0) {
        if (this._real.workers.size > 0) {
          await this._realBroadcastLoad(delta, 'coordinator', 0);
        } else {
          for (const r of delta) this._initRecord(r);
        }
      }
      return rec.handle;
    }
    const rec = this._loadModule(canonical, { flags, hostEdge: true });
    return rec.handle;
  }

  /** Synchronous dlopen: the library and its closure must already
   *  be local (see loadModule for the retrieving form). Returns
   *  the handle; throws TinycDylinkError on failure. Like the
   *  guest dlopen, this takes a library *name*, searched through
   *  the process's search scope; a path spelling fails by name.
   *  In a threaded process the synchronous form does not exist —
   *  a load can run constructors on another context and wait for
   *  replicas — and it fails by name (§2.3). */
  dlopen(path, flags = RTLD_LAZY) {
    if (this._threaded) {
      throw new TinycDylinkError(
        'tinyc: dlopen: a threaded process loads asynchronously; ' +
        'use loadModule (threads design §2.3)');
    }
    if (typeof path === 'string' && path.includes('/')) {
      throw new TinycDylinkError(
        `tinyc: dlopen: "${path}": dlopen takes a library name, ` +
        `not a path — where a name is found is decided by the ` +
        `main module's manifest search_dirs`);
    }
    const scope = this._processSearch();
    const canonical = this._resolveLibraryLocal(path, scope);
    if (canonical === null) {
      const searched = libraryCandidates(
        path, scope.searchDirs, scope.originDir, scope.pathBase);
      throw new TinycDylinkError(
        `tinyc: dlopen: "${path}" is not present locally ` +
        `(searched: ${searched.join(', ')})`);
    }
    return this._loadModule(canonical, { flags, hostEdge: true }).handle;
  }

  /** The handle of an already-loaded module, by canonical path
   *  or by library name (the same name resolution as dlopen,
   *  without loading anything), or 0. */
  moduleHandle(path) {
    if (typeof path === 'string' && path.includes('/')) {
      const rec = this._modules.get(canonicalModulePath(path, '/sysroot'));
      return rec ? rec.handle : 0;
    }
    const scope = this._processSearch();
    const dirs = searchDirsResolved(scope.searchDirs, scope.originDir);
    for (const form of libraryNameForms(path)) {
      const byName = this._modulesByName.get(form);
      if (byName) return byName.handle;
      for (const dir of dirs) {
        const rec = this._modules.get(normalizeVfsPath(`${dir}/${form}`));
        if (rec) return rec.handle;
      }
    }
    return 0;
  }

  dlsym(handle, name) {
    const value = this._dlsym(handle, name);
    if (value === 0) {
      const msg = this._dlerror ?? 'tinyc: dlsym failed';
      this._dlerror = null;
      throw new TinycDylinkError(msg);
    }
    return value;
  }

  dlclose(handle) {
    const rc = this._dlclose(handle, null);
    if (rc !== 0) {
      const msg = this._dlerror ?? 'tinyc: dlclose failed';
      this._dlerror = null;
      throw new TinycDylinkError(msg);
    }
    return 0;
  }

  /** Call an exported function of a loaded module by handle and
   *  name — the host counterpart of a guest function pointer.
   *  In a threaded process the call executes guest code, so it
   *  returns a promise: through the scheduler as a host
   *  operation in the simulated tier, delegated to the main
   *  thread's worker in the real tier (§2.3). */
  callExport(handle, name, ...args) {
    const record = this._handles.get(handle);
    if (!record?.instance) {
      throw new TinycDylinkError(`tinyc: callExport: unknown handle ${handle}`);
    }
    const fn = record.instance.exports[name];
    if (typeof fn !== 'function') {
      throw new TinycDylinkError(
        `tinyc: module "${record.canonical}" does not export "${name}"`);
    }
    if (this._scheduler) {
      return this._scheduler.enqueueHostOp(async () => {
        if (this._jspi) return WebAssembly.promising(fn)(...args);
        return fn(...args);
      });
    }
    if (this._threaded) return this._realCallExport(record, name, args);
    return fn(...args);
  }

  /** Read a variable exported by a loaded module, as an i32.
   *  A TLS variable reads the acting thread's area (§7.2). */
  readExportI32(handle, name) {
    const record = this._handles.get(handle);
    if (!record) throw new TinycDylinkError(`tinyc: readExportI32: unknown handle ${handle}`);
    const e = record.exports.get(name);
    if (!e || e.kind !== 1) {
      throw new TinycDylinkError(
        `tinyc: module "${record.canonical}" does not export variable "${name}"`);
    }
    const addr = this._symbolAddress({ ...e, record }, this._actingTid());
    return new DataView(this.memory.buffer).getInt32(addr, true);
  }

  writeExportI32(handle, name, value) {
    const record = this._handles.get(handle);
    if (!record) throw new TinycDylinkError(`tinyc: writeExportI32: unknown handle ${handle}`);
    const e = record.exports.get(name);
    if (!e || e.kind !== 1) {
      throw new TinycDylinkError(
        `tinyc: module "${record.canonical}" does not export variable "${name}"`);
    }
    const addr = this._symbolAddress({ ...e, record }, this._actingTid());
    new DataView(this.memory.buffer).setInt32(addr, value | 0, true);
  }

  /** Load raw module bytes as the process's main module and run
   *  it. This is the process machinery's own entry: the package's
   *  run paths (TinycState.run, Tinyc.callMain, Tinyc.runWasmFile,
   *  the product runtime) call it with the product bytes they
   *  produced or read inside the package; embedders run products
   *  through those paths and through instance.createProcess's
   *  path-based loading (dlopen, loadModule) instead. Two forms
   *  arrive here, because the output form derives
   *  from the link content: a dylink main module (unit envelope),
   *  whose exports enter the global symbol table, and a
   *  standalone module (raw wasm), which runs on its own memory
   *  with this process's io, args, shims and imports. The entry
   *  is options.entry when given, else _start, else main(argc,
   *  argv) with the process's args (a standalone main is called
   *  as main(0, 0): it has no argv area). Running the main
   *  module ends the process: every loaded dylink module is
   *  finalized in reverse load order. Returns the entry's return
   *  value, or { exitCode } for a _start / main entry. In a
   *  threaded process a dylink main's result comes back as a
   *  promise for the same shape (§2.3); a standalone module in a
   *  threaded process with JSPI also returns a promise (its
   *  async transport shims suspend through JSPI), and runs
   *  synchronously only in an unthreaded process. */
  runMainModule(bytes, options = {}) {
    if (!isDylinkUnit(bytes)) {
      const result = this._runStandaloneModule(bytes, options);
      // A threaded process's runMainModule is promise-shaped;
      // a standalone module executes synchronously (it has no
      // thread machinery to drive), so wrap its result.
      return this._threaded ? Promise.resolve(result) : result;
    }
    if (this._threaded) {
      if (this.threadTier === 'real') {
        return this._runMainModuleReal(bytes, options);
      }
      return this._runMainModuleSim(bytes, options);
    }
    return this._runMainModuleSync(bytes, options);
  }

  /** Run a standalone main module (raw wasm, no envelope) with
   *  this process's io, args, shims and imports. The module owns
   *  its memory and exports; nothing enters the process's global
   *  symbol table and no other module is loaded or finalized. */
  _runStandaloneModule(bytes, options = {}) {
    if (this._main) {
      throw new TinycDylinkError('tinyc: this process already has a main module');
    }
    const module = bytes instanceof WebAssembly.Module
      ? bytes : new WebAssembly.Module(bytes);
    const names = new Set(WebAssembly.Module.exports(module).map((e) => e.name));
    let entry = options.entry;
    let callArgs = options.callArgs;
    let wrap = false;
    if (entry === undefined && !names.has('_start')) {
      if (!names.has('main')) {
        throw new TinycDylinkError(
          'tinyc: standalone main module exports neither _start nor main');
      }
      entry = 'main';
      callArgs = [0, 0];
      wrap = true;
    }
    const runOptions = {
      args: this._args,
      env: this._envOption ?? undefined,
      shims: this._shimsOption ?? undefined,
      imports: this._importsOption ?? undefined,
      stdin: this._stdinOption ?? undefined,
      io: this._byteIO,
      fileSystem: this._processFileSystem,
      _libtcc1: this._standaloneLibtcc1(),
      entry,
      callArgs,
    };
    // In a threaded process with JSPI the standalone module runs
    // through the JSPI standalone path (runWasmModule): its async
    // transport shims suspend the entry instead of handing it a
    // dropped promise. A standalone guest that links a default
    // library statically (the form the wasm32 sysroot's archives
    // produce) calls exactly those shims; on the synchronous path
    // their return values would read as 0 and every transport
    // call would silently no-op. runMainModule's threaded shape
    // is promise-based already, so the promise simply propagates.
    if (this._threaded && this._jspi) {
      return Promise.resolve(runWasmModule(module, runOptions))
        .then((result) => {
          if (this._io) flushIO(this._io);
          return wrap && typeof result === 'number'
            ? { exitCode: result } : result;
        });
    }
    const result = runWasmModuleSync(module, runOptions);
    if (this._io) flushIO(this._io);
    return wrap && typeof result === 'number' ? { exitCode: result } : result;
  }

  /** The libtcc1 helper exports for a standalone main: the
   *  attached instance's pre-instantiated unit when there is
   *  one, else the exports of the unit this process's loader
   *  places first (the same _loadLibtcc1 step a dylink main
   *  gets), harvested from its instance. Undefined when no
   *  unit is available: helper imports then fail as
   *  unresolved, as they do for a dylink main without the
   *  unit. The standalone guest runs in this context and
   *  calls this context's instance directly, so a record
   *  whose init is still deferred (the real tier defers it
   *  to the §5.4 protocol, which only dylink runs drive) is
   *  initialized here first: without its init the unit's
   *  stack pointer is still 0 and the first helper call
   *  traps. This is the coordinator-as-initiator case of
   *  §5.4, the same completion the host loadModule performs
   *  when no worker exists. */
  _standaloneLibtcc1() {
    if (this._tinyc?._libtcc1Exports) return this._tinyc._libtcc1Exports;
    try { this._loadLibtcc1(); } catch { /* unit unavailable */ }
    const rec = this._modules.get('/sysroot/lib/libtcc1.tinyc.js');
    if (rec && rec.state === 'instantiated') this._initRecord(rec);
    const ex = rec?.instance?.exports;
    if (!ex) return undefined;
    const out = {};
    for (const [k, v] of Object.entries(ex)) {
      if (typeof v === 'function') out[k] = v;
    }
    return Object.keys(out).length ? out : undefined;
  }

  /** The main thread's step in a simulated-tier process: load
   *  the main module and run its entry on a parkable stack
   *  (§4.2), so even load-time constructors may block or
   *  dlopen. Resolves with the runMainModule result shape. */
  _invokeMainThread(bytes, options) {
    if (this._main) {
      throw new TinycDylinkError('tinyc: this process already has a main module');
    }
    if (this._modules.size > 0) {
      throw new TinycDylinkError(
        'tinyc: a main module must be the first module loaded into a process');
    }
    const canonical = canonicalModulePath(options.path ?? '/a.out', '/');
    const lib = libraryFromBytes(canonical, bytes);
    this._libraries.set(canonical, lib);
    const record = this._loadModule(canonical, {
      flags: RTLD_GLOBAL | RTLD_NOW, isMain: true, lib,
    });
    this._main = record;
    this._holder.instance = record.instance;
    // The main thread's pthread_key value array is allocated
    // only now: before the main module's load, the allocator
    // frontier still starts at 1024, inside the span the main
    // module's data image is about to land on.
    const mainThread = this._scheduler?.mainThread;
    if (mainThread && !mainThread.keyValuesAddr) {
      mainThread.keyValuesAddr = this._regionAlloc(128 * 4, 4);
    }
    const exports = record.instance.exports;
    const invoke = (fn, args) => this._jspi
      ? WebAssembly.promising(fn)(...args)
      : Promise.resolve(fn(...args));
    if (options.entry !== undefined) {
      const fn = exports[options.entry];
      if (typeof fn !== 'function') {
        throw new TinycDylinkError(
          `tinyc: main module does not export "${options.entry}"`);
      }
      return invoke(fn, options.callArgs ?? []);
    }
    if (typeof exports._start === 'function') {
      return invoke(exports._start, []).then(() => ({ exitCode: 0 }));
    }
    if (typeof exports.main === 'function') {
      const { argc, argv } = this._mainArgv(options);
      return invoke(exports.main, [argc, argv])
        .then((rc) => ({ exitCode: rc | 0 }));
    }
    throw new TinycDylinkError(
      'tinyc: main module exports neither _start nor main');
  }

  /** Drive a simulated-tier run to process end (§2.3's three
   *  rules, classified by the scheduler), then finalize in
   *  reverse load order on the main thread's context. */
  async _runMainModuleSim(bytes, options) {
    const sched = this._scheduler;
    const main = sched.mainThread;
    main.mainEntry = true;
    main.invoke = () => this._invokeMainThread(bytes, options);
    sched.drivingRun = true;
    sched.runnable.push(main);
    const completion = sched.runCompletion();
    sched.kick();
    const end = await completion;
    sched.drivingRun = false;
    // Finalizers run with the main thread's context installed.
    sched.contextOwner = null;
    this._installThreadContext(main);
    this._teardown();
    if (this._io) flushIO(this._io);
    switch (end.type) {
      case 'exit': return { exitCode: end.code };
      case 'entry': return end.result;
      case 'all-exited': return { exitCode: 0 };
      case 'fault': throw end.error;
      case 'deadlock': throw end.error;
      default: throw new TinycDylinkError('tinyc: the run ended abnormally');
    }
  }

  // -- the real tier: coordinator (threads design §5) ------------------

  _workerUrl() {
    if (this._real.workerUrl) return this._real.workerUrl;
    this._real.workerUrl = this._workerUrlOption ??
      new URL('./worker.mjs', import.meta.url).href;
    return this._real.workerUrl;
  }

  /** Shared-memory setup for the real tier, done once, lazily:
   *  the control block, the pthread key destructor table
   *  (§7.1), the thread-record directory, and the stdin byte
   *  string with its atomic cursor (§5.6). */
  _realSetup() {
    const R = this._real;
    if (R.control) return;
    R.control = this._reserveStatic(64, 4);
    R.keyTableAddr = this._reserveStatic(128 * 4, 4);
    R.dirAddr = this._reserveStatic(DIR_BLOCKS * 4, 4);
    this._regionTable();
    const stdin = this._stdinOption;
    if (stdin !== null && stdin !== undefined) {
      const bytes = typeof stdin === 'string'
        ? textEncoder.encode(stdin) : stdin;
      const addr = this._reserveStatic(bytes.length, 4);
      new Uint8Array(this.memory.buffer).set(bytes, addr);
      this._writeI32(R.control + CB_STDIN_ADDR, addr);
      this._writeI32(R.control + CB_STDIN_LEN, bytes.length);
    }
    R.mainRecordAddr = this._allocThreadRecord(1);
  }

  _allocThreadRecord(tid) {
    const addr = this._reserveStatic(32, 4);
    const dv = new DataView(this.memory.buffer);
    for (let i = 0; i < 32; i += 4) dv.setInt32(addr + i, 0, true);
    this._dirSet(tid, addr);
    return addr;
  }

  /** The directory block covering `tid` (§6.6), or 0 when the
   *  tid is past the table's arithmetic cap. With `create`, a
   *  missing block is reserved, zeroed and published by CAS —
   *  the same protocol the workers use (threads.mjs), so a
   *  race between a worker registering its thread and the
   *  coordinator registering the main record has one winner
   *  and the loser discards its block. */
  _dirBlock(tid, create) {
    const idx = tid >> 13;
    if (idx < 0 || idx >= DIR_BLOCKS) return 0;
    const view = new Int32Array(this.memory.buffer);
    const at = this._real.dirAddr / 4 + idx;
    let block = Atomics.load(view, at);
    if (block || !create) return block;
    const fresh = this._reserveStatic(DIR_BLOCK_TIDS * 4, 4);
    new Uint8Array(this.memory.buffer)
      .fill(0, fresh, fresh + DIR_BLOCK_TIDS * 4);
    const prev = Atomics.compareExchange(view, at, 0, fresh);
    return prev === 0 ? fresh : prev;
  }

  _dirSet(tid, recordAddr) {
    const block = this._dirBlock(tid, true);
    if (!block) return;
    Atomics.store(new Int32Array(this.memory.buffer),
      block / 4 + (tid & (DIR_BLOCK_TIDS - 1)), recordAddr);
  }

  _dirClear(tid) {
    const block = this._dirBlock(tid, false);
    if (!block) return;
    Atomics.store(new Int32Array(this.memory.buffer),
      block / 4 + (tid & (DIR_BLOCK_TIDS - 1)), 0);
  }

  // -- the thread-region allocator (§3.1) ---------------------

  /** The shared class table for thread-region size classes,
   *  reserved once per threaded process. */
  _regionTable() {
    if (!this._regionTableAddr) {
      const addr = this._reserveStatic(REGION_TABLE_SIZE, 16);
      new Uint8Array(this.memory.buffer)
        .fill(0, addr, addr + REGION_TABLE_SIZE);
      this._regionTableAddr = addr;
    }
    return this._regionTableAddr;
  }

  _regionLock() {
    const view = new Int32Array(this.memory.buffer);
    while (Atomics.compareExchange(view, ALLOC_LOCK_WORD / 4, 0, 1) !== 0) {
      // Never held across a wait; a plain spin is brief.
    }
  }

  _regionUnlock() {
    const view = new Int32Array(this.memory.buffer);
    Atomics.store(view, ALLOC_LOCK_WORD / 4, 0);
    Atomics.notify(view, ALLOC_LOCK_WORD / 4, 1);
  }

  /** Find (or create) the class entry for (size, align); the
   *  caller holds the region lock. */
  _regionClass(size, align, create) {
    const table = this._regionTableAddr;
    const dv = new DataView(this.memory.buffer);
    const count = dv.getInt32(table, true);
    for (let i = 0; i < count; i++) {
      const at = table + 16 + i * 16;
      if (dv.getInt32(at, true) === size &&
          dv.getInt32(at + 4, true) === align) return at;
    }
    if (!create || count >= REGION_CLASSES) return 0;
    const at = table + 16 + count * 16;
    dv.setInt32(at, size, true);
    dv.setInt32(at + 4, align, true);
    dv.setInt32(at + 8, 0, true);
    dv.setInt32(at + 12, 0, true);
    dv.setInt32(table, count + 1, true);
    return at;
  }

  /** Allocate a thread region of an exact size class: a
   *  reaped thread's region of the same class is recycled
   *  before the bump frontier advances. In a non-threaded
   *  process there is nothing to reclaim — the single thread
   *  lives to process end — and the plain reserve serves, so
   *  the 0.4.0 layout is untouched. */
  _regionAlloc(size, align) {
    align = align || 4;
    if (!this._threaded) return this._reserveStatic(size, align);
    this._regionTable();
    let addr = 0;
    this._regionLock();
    try {
      const cls = this._regionClass(size, align, true);
      if (cls) {
        const head = this._readI32(cls + 8);
        if (head) {
          addr = head;
          this._writeI32(cls + 8, this._readI32(head));
        }
      }
    } finally {
      this._regionUnlock();
    }
    if (!addr) return this._reserveStatic(size, align);
    if (size <= REGION_ZERO_MAX) {
      new Uint8Array(this.memory.buffer).fill(0, addr, addr + size);
    }
    return addr;
  }

  /** Return a thread region to its class free list. */
  _regionFree(addr, size, align) {
    if (!addr || !this._threaded) return;
    align = align || 4;
    this._regionTable();
    this._regionLock();
    try {
      const cls = this._regionClass(size, align, true);
      if (cls) {
        this._writeI32(addr, this._readI32(cls + 8));
        this._writeI32(cls + 8, addr);
      }
    } finally {
      this._regionUnlock();
    }
  }

  _bootData(tid, entry, extra = {}) {
    const R = this._real;
    const modules = this._loadOrder.map((record) => ({
      canonical: record.canonical,
      memoryBase: record.memoryBase,
      tableBase: record.tableBase,
      handle: record.handle,
      global: record.global ? 1 : 0,
      manifest: record.lib.manifest,
      bodyBytes: record.bodyBytes ?? record.lib.bodyBytes,
      exports: [...record.exports].map(([name, e]) =>
        [name, { kind: e.kind, value: e.value, tls: e.tls ? 1 : 0 }]),
      // Workers receive the coordinator's *resolved* canonical
      // paths for the needed edges, never the recorded names:
      // name resolution (the declaring module's search_dirs)
      // happens once, here, so a replica's visibility checks
      // compare canonical paths with canonical paths.
      needed: record.neededRecords.map((r) => r.canonical),
    }));
    const got = [];
    for (const [key, e] of this._got) {
      if (!e.filled) continue;
      const [kind, name] = [key.slice(0, key.indexOf(':')), key.slice(key.indexOf(':') + 1)];
      got.push(kind === 'tls'
        ? { kind, name, definer: e.definer?.canonical ?? '', offset: e.offset }
        : { kind, name, value: e.global.value });
    }
    const slots = [...this._slotDesc].map(([slot, d]) => ({ slot, ...d }));
    return {
      type: 'tinyc-thread-boot',
      threadId: tid,
      isMain: tid === 1,
      memory: this.memory,
      controlAddr: R.control,
      keyTableAddr: R.keyTableAddr,
      dirAddr: R.dirAddr,
      regionTableAddr: this._regionTableAddr,
      hostImports: [...this._hostProvidedFns.keys()],
      recordAddr: extra.recordAddr ?? 0,
      keyArrayAddr: extra.keyArrayAddr ?? 0,
      args: [...this._args],
      env: { ...R.envMap },
      tableFree: this._tableFree,
      modules, got, slots,
      entry,
      regions: extra.regions ?? {},
    };
  }

  _spawnWorker(tid, boot, info = {}) {
    const worker = new Worker(this._workerUrl(), { type: 'module' });
    const entry = {
      worker, recordAddr: info.recordAddr ?? 0,
      alive: true, isMain: Boolean(info.isMain),
    };
    this._real.workers.set(tid, entry);
    worker.addEventListener('message', (ev) => this._onWorkerMessage(tid, ev.data));
    worker.addEventListener('error', (ev) => {
      this._settleMainRun({
        type: 'fault',
        error: new Error(
          `tinyc: thread ${tid}'s worker failed: ${ev.message ?? 'unknown error'}`),
      });
    });
    if (entry.recordAddr) {
      // A worker booted with the current layout has, by
      // construction, every replica the last task posted.
      this._writeI32(entry.recordAddr + TR_ACK, this._real.nextLoadSeq - 1);
    }
    worker.postMessage(boot);
    return entry;
  }

  _settleMainRun(end) {
    const R = this._real;
    if (!R || !R.mainRun) return;
    const { resolve } = R.mainRun;
    R.mainRun = null;
    resolve(end);
  }

  /** Drive a real-tier run: lay out the main module, boot the
   *  main thread's worker with it, and wait for the process
   *  end the workers report (§2.3). Finalization runs on the
   *  coordinator's replicas (§5.5). */
  async _runMainModuleReal(bytes, options) {
    if (this._main) {
      throw new TinycDylinkError('tinyc: this process already has a main module');
    }
    if (this._modules.size > 0) {
      throw new TinycDylinkError(
        'tinyc: a main module must be the first module loaded into a process');
    }
    const canonical = canonicalModulePath(options.path ?? '/a.out', '/');
    const lib = libraryFromBytes(canonical, bytes);
    this._libraries.set(canonical, lib);
    const record = this._loadModule(canonical, {
      flags: RTLD_GLOBAL | RTLD_NOW, isMain: true, lib,
    });
    this._main = record;
    this._holder.instance = record.instance;
    this._realSetup();
    const regions = {};
    for (const rec of this._loadOrder) {
      regions[rec.canonical] = {
        stackBase: null,
        tlsArea: rec.meta.tlsSize > 0 ? this._tlsAreaFor(1, rec) : 0,
      };
    }
    const boot = this._bootData(1, {
      kind: 'main', canonical,
      runOptions: {
        entry: options.entry ?? null,
        callArgs: options.callArgs ?? [],
      },
    }, { recordAddr: this._real.mainRecordAddr, regions });
    const settled = new Promise((resolve) => {
      this._real.mainRun = { resolve };
    });
    this._spawnWorker(1, boot, { isMain: true, recordAddr: this._real.mainRecordAddr });
    const end = await settled;
    this._realTeardown();
    if (this._io) flushIO(this._io);
    switch (end.type) {
      case 'exit': return { exitCode: end.code };
      case 'entry': return end.result;
      case 'all-exited': return { exitCode: 0 };
      case 'fault': throw end.error;
      default: throw new TinycDylinkError('tinyc: the run ended abnormally');
    }
  }

  /** Process end in the real tier is a coordinator act (§5.5):
   *  finalize every module on the coordinator's replica — with
   *  the module's stack top installed through the swap export
   *  first (§5.1) — in reverse load order, then terminate the
   *  remaining workers. */
  _realTeardown() {
    if (this._ended) return;
    this._ended = true;
    for (let i = this._loadOrder.length - 1; i >= 0; i--) {
      const rec = this._loadOrder[i];
      if (rec.state !== 'loaded' && rec.state !== 'instantiated') continue;
      rec.state = 'closed';
      try {
        const swap = rec.instance.exports.__tinyc_dylink_swap_sp;
        if (typeof swap === 'function') {
          swap(rec.memoryBase + rec.meta.memSize);
        }
        rec.instance.exports.__tinyc_dylink_fini(rec.handle, 1);
      } catch { /* a trapping finalizer cannot stop teardown */ }
    }
    for (const { worker } of this._real.workers.values()) {
      try { worker.terminate(); } catch { /* already gone */ }
    }
    this._real.workers.clear();
  }

  /** §5.4: broadcast a load delta to every live worker and
   *  collect acknowledgements. initBy 'coordinator' runs the
   *  inits here once all replicas exist; 'requester' leaves
   *  init to the requesting worker, which signals through the
   *  load-done word. Resolves when the load is complete
   *  process-wide. */
  async _realBroadcastLoad(delta, initBy, requesterTid) {
    const R = this._real;
    const seq = R.nextLoadSeq++;
    const payloadAddr = this._writeLoadTask(seq, delta, initBy, requesterTid);
    const view = new Int32Array(this.memory.buffer);
    Atomics.store(view, (R.control + CB_TASK_ADDR) / 4, payloadAddr);
    Atomics.store(view, (R.control + CB_LOAD_SEQ) / 4, seq);
    Atomics.notify(view, (R.control + CB_LOAD_SEQ) / 4);
    // Collect acks: every live worker's record word reaches
    // seq. Workers spawned later boot with the post-load
    // layout and count as acked from their spawn (§5.4).
    for (;;) {
      let done = true;
      for (const [tid, w] of R.workers) {
        if (!w.alive) continue;
        if (!w.recordAddr) continue;
        if (this._readI32(w.recordAddr + TR_ACK) < seq) { done = false; break; }
      }
      if (done) break;
      await new Promise((r) => setTimeout(r, 2));
    }
    Atomics.store(view, (R.control + CB_ACKS_DONE) / 4, seq);
    Atomics.notify(view, (R.control + CB_ACKS_DONE) / 4);
    if (initBy === 'coordinator') {
      // Publish each module's baked stack top (the value its
      // init left in the stack pointer) for the main thread's
      // worker, whose replica never runs init (§3.1, §5.4).
      const topsAddr = this._reserveStatic(delta.length * 4, 4);
      delta.forEach((rec, i) => {
        this._initRecord(rec);
        const swap = rec.instance.exports.__tinyc_dylink_swap_sp;
        let baked = 0;
        if (typeof swap === 'function') { baked = swap(0); swap(baked); }
        this._writeI32(topsAddr + i * 4, baked);
      });
      this._writeI32(payloadAddr + 36, topsAddr);
      Atomics.store(view, (R.control + CB_LOAD_DONE) / 4, seq);
      Atomics.notify(view, (R.control + CB_LOAD_DONE) / 4);
    } else {
      // The requesting worker runs init and sets the word.
      while (this._readI32(R.control + CB_LOAD_DONE) < seq) {
        if (this._readI32(R.control + CB_LOAD_FAILED) === seq) {
          throw new TinycDylinkError(this._readTaskError(payloadAddr));
        }
        await new Promise((r) => setTimeout(r, 2));
      }
      for (const rec of delta) rec.state = 'loaded';
    }
    R.lastTaskIndex = this._loadOrder.length;
    // Spawns gated on this load may proceed with the new layout.
    for (const spawn of R.spawnQueue.splice(0)) {
      this._spawnWorker(spawn.tid, this._bootData(spawn.tid,
        { kind: 'start', slot: spawn.slot, arg: spawn.arg },
        { recordAddr: spawn.recordAddr, regions: spawn.regions,
          keyArrayAddr: spawn.keyArrayAddr }),
        { recordAddr: spawn.recordAddr });
    }
  }

  _readTaskError(payloadAddr) {
    const dv = new DataView(this.memory.buffer);
    const len = dv.getInt32(payloadAddr + 40, true);
    const bytes = new Uint8Array(this.memory.buffer)
      .subarray(payloadAddr + 44, payloadAddr + 44 + len);
    return `tinyc: load failed in the requesting worker: ` +
      textDecoder.decode(bytes);
  }

  /** Serialize a load task into shared memory (see threads.mjs
   *  for the reader). Returns the payload address. */
  _writeLoadTask(seq, delta, initBy, requesterTid) {
    const enc = textEncoder;
    const chunks = [];
    let size = 44;
    const push = (bytes) => { chunks.push(bytes); size += bytes.length; };
    const gotEntries = [];
    for (const [key, e] of this._got) {
      if (!e.filled) continue;
      const idx = key.indexOf(':');
      gotEntries.push({
        kind: key.slice(0, idx), name: key.slice(idx + 1),
        value: e.global.value,
        definer: e.definer?.canonical ?? '', offset: e.offset ?? 0,
      });
    }
    const head = new DataView(new ArrayBuffer(44));
    const requested = delta[delta.length - 1];
    head.setInt32(0, seq, true);
    head.setInt32(4, initBy === 'requester' ? 1 : 0, true);
    head.setInt32(8, requesterTid, true);
    head.setInt32(12, requested ? requested.handle : 0, true);
    head.setInt32(16, delta.length, true);
    head.setInt32(20, this._tableFree, true);
    head.setInt32(24, gotEntries.length, true);
    head.setInt32(28, this._slotDesc.size, true);
    push(new Uint8Array(head.buffer));
    const w32 = (v) => {
      const b = new Uint8Array(4);
      new DataView(b.buffer).setInt32(0, v | 0, true);
      push(b);
    };
    const wstr = (s) => {
      const bytes = enc.encode(s);
      w32(bytes.length);
      push(bytes);
      const pad = (4 - (bytes.length % 4)) % 4;
      if (pad) push(new Uint8Array(pad));
    };
    for (const g of gotEntries) {
      w32(g.kind === 'func' ? 0 : g.kind === 'mem' ? 1 : 2);
      wstr(g.name);
      w32(g.value);
      wstr(g.definer);
      w32(g.offset);
    }
    for (const [slot, d] of this._slotDesc) {
      w32(slot);
      w32(d.kind === 'stub' ? 0 : d.kind === 'shim' ? 1 : 2);
      wstr(d.name);
      wstr(d.params.join(','));
      wstr(d.results.join(','));
    }
    for (const rec of delta) {
      wstr(rec.canonical);
      w32(rec.memoryBase);
      w32(rec.tableBase);
      w32(rec.handle);
      w32(rec.global ? 1 : 0);
      const manifestJson = enc.encode(JSON.stringify(rec.lib.manifest));
      w32(manifestJson.length);
      push(manifestJson);
      const pad = (4 - (manifestJson.length % 4)) % 4;
      if (pad) push(new Uint8Array(pad));
      const body = rec.bodyBytes ?? rec.lib.bodyBytes;
      w32(body.length);
      push(body);
      const pad2 = (4 - (body.length % 4)) % 4;
      if (pad2) push(new Uint8Array(pad2));
      // The module's needed edges as resolved canonical paths
      // (see _bootData): the workers never resolve names.
      const needed = rec.neededRecords.map((r) => r.canonical);
      w32(needed.length);
      for (const n of needed) wstr(n);
    }
    const hostImports = [...this._hostProvidedFns.keys()];
    w32(hostImports.length);
    for (const key of hostImports) wstr(key);
    const addr = this._reserveStatic(size, 4);
    const m = new Uint8Array(this.memory.buffer);
    let at = addr;
    for (const c of chunks) { m.set(c, at); at += c.length; }
    return addr;
  }

  /** A guest dlopen from a worker (§5.4): resolve and lay out
   *  here, broadcast, and let the requesting worker run init
   *  and complete its own call. Serialized with other loads. */
  async _realGuestLoad(msg) {
    const R = this._real;
    R.loadQueue.push(msg);
    if (R.loadsInFlight > 0) return;
    while (R.loadQueue.length > 0) {
      const req = R.loadQueue[0];
      R.loadsInFlight++;
      try {
        // A guest dlopen request carries a library name, like
        // every dlopen: a path spelling fails by name (the
        // failure is reported to the requesting worker through
        // the task area below); a bare name resolves through
        // the process's search scope, retrieving as needed.
        if (typeof req.path === 'string' && req.path.includes('/')) {
          throw new TinycDylinkError(
            `tinyc: dlopen: "${req.path}": dlopen takes a library ` +
            `name, not a path — where a name is found is decided ` +
            `by the main module's manifest search_dirs`);
        }
        const canonical = await this._prefetchByName(req.path);
        const before = this._loadOrder.length;
        this._loadModule(canonical, {
          flags: req.flags, requester: null, runtimeEdge: true,
        });
        const delta = this._loadOrder.slice(before);
        await this._realBroadcastLoad(delta, 'requester', req.fromTid);
      } catch (err) {
        // Name the failure in the task area the requester polls.
        const seq = R.nextLoadSeq;
        const bytes = textEncoder.encode(err.message);
        const addr = this._reserveStatic(44 + bytes.length + 4, 4);
        const dv = new DataView(this.memory.buffer);
        dv.setInt32(addr + 8, req.fromTid, true);
        dv.setInt32(addr + 40, bytes.length, true);
        new Uint8Array(this.memory.buffer).set(bytes, addr + 44);
        const view = new Int32Array(this.memory.buffer);
        Atomics.store(view, (R.control + CB_TASK_ADDR) / 4, addr);
        Atomics.store(view, (R.control + CB_LOAD_SEQ) / 4, seq);
        Atomics.store(view, (R.control + CB_LOAD_FAILED) / 4, seq);
        Atomics.notify(view, (R.control + CB_LOAD_SEQ) / 4);
        R.nextLoadSeq++;
      } finally {
        R.loadsInFlight--;
        R.loadQueue.shift();
      }
    }
  }

  /** Delegate a host callExport to the main thread's worker
   *  (§5.5): the call runs on the main thread's context at its
   *  next wait point, and the result returns by message. */
  _realCallExport(record, name, args) {
    const R = this._real;
    const main = R.workers.get(1);
    if (!main || !main.alive) {
      throw new TinycDylinkError(
        'tinyc: callExport: a real-tier process delegates calls ' +
        'to its main thread worker, and none is live');
    }
    for (const a of args) {
      if (typeof a !== 'number') {
        throw new TinycDylinkError(
          'tinyc: callExport: real-tier delegation carries i32 arguments only');
      }
    }
    const seq = R.nextCallSeq++;
    const enc = textEncoder;
    const cBytes = enc.encode(record.canonical);
    const nBytes = enc.encode(name);
    const size = 16 + cBytes.length + 4 + nBytes.length + 4 + args.length * 4;
    const addr = this._reserveStatic(size + 8, 4);
    const dv = new DataView(this.memory.buffer);
    const m = new Uint8Array(this.memory.buffer);
    let at = addr;
    dv.setInt32(at, seq, true); at += 4;
    dv.setInt32(at, 0, true); at += 4;   // result value (worker's)
    dv.setInt32(at, cBytes.length, true); at += 4;
    m.set(cBytes, at); at += cBytes.length;
    at += (4 - (cBytes.length % 4)) % 4;
    dv.setInt32(at, nBytes.length, true); at += 4;
    m.set(nBytes, at); at += nBytes.length;
    at += (4 - (nBytes.length % 4)) % 4;
    dv.setInt32(at, args.length, true); at += 4;
    for (const a of args) { dv.setInt32(at, a | 0, true); at += 4; }
    const view = new Int32Array(this.memory.buffer);
    Atomics.store(view, (R.control + CB_CALL_TASK_ADDR) / 4, addr);
    Atomics.store(view, (R.control + CB_CALL_SEQ) / 4, seq);
    Atomics.notify(view, (R.control + CB_CALL_SEQ) / 4);
    return new Promise((resolve, reject) => {
      R.callWaiters.set(seq, { resolve, reject });
    });
  }

  /** Reap a created thread in the real tier (§6.6). The
   *  exiting worker has already returned the thread's big
   *  regions — its per-module stacks and TLS areas and its
   *  key array — before its exit became observable; what
   *  remains here is the record itself, freed last, and its
   *  directory entry. The main thread's record is never
   *  reaped; it lives to teardown. */
  _reapRealThread(tid) {
    const w = this._real?.workers.get(tid);
    if (!w || w.reaped || !w.recordAddr) return;
    w.reaped = true;
    this._regionFree(w.recordAddr, 32, 4);
    this._dirClear(tid);
  }

  /** Execute one proxied host call (§5.7). The worker that
   *  owns the block is blocked on its futex word; the
   *  coordinator never blocks — a synchronous result is
   *  written back at once, a thenable's when it settles, and
   *  in both cases the answer lands in the block before the
   *  word is set and notified. Blocks are per thread, so
   *  concurrent calls from different workers proceed and
   *  complete in any order. A throw or a rejection crosses
   *  back as the error text the worker's stub rethrows. */
  _realHostCall(msg) {
    const base = msg.slot;
    if (!base) return;
    const dv = new DataView(this.memory.buffer);
    const m = new Uint8Array(this.memory.buffer);
    const view = new Int32Array(this.memory.buffer);
    const finish = (status, apply) => {
      try { if (apply) apply(); } finally {
        dv.setInt32(base + PX_STATUS, status, true);
        Atomics.store(view, base / 4, PX_DONE);
        Atomics.notify(view, base / 4);
      }
    };
    const fail = (text) => finish(PX_ERROR, () => {
      const bytes = textEncoder.encode(String(text))
        .subarray(0, PX_ERR_MAX);
      m.set(bytes, base + PX_ERR);
      dv.setInt32(base + PX_ERRLEN, bytes.length, true);
    });
    try {
      const nameLen = dv.getInt32(base + PX_NAMELEN, true);
      const key = textDecoder.decode(
        m.slice(base + PX_NAME, base + PX_NAME + nameLen));
      const fn = this._hostProvidedFns.get(key);
      if (typeof fn !== 'function') {
        fail(`tinyc: host function "${key}" is not registered ` +
          `with this process`);
        return;
      }
      const nargs = dv.getInt32(base + PX_NARGS, true);
      const args = [];
      for (let i = 0; i < nargs; i++) {
        const code = m[base + PX_ARGTYPES + i];
        const at = base + PX_ARGS + i * 8;
        if (code === 1) args.push(dv.getInt32(at, true));
        else if (code === 2) args.push(dv.getBigInt64(at, true));
        else if (code === 3) args.push(dv.getFloat32(at, true));
        else if (code === 4) args.push(dv.getFloat64(at, true));
        else {
          fail(`tinyc: host function "${key}": argument ${i} ` +
            `carries an unknown type code ${code}`);
          return;
        }
      }
      const resCode = dv.getInt32(base + PX_RESTYPE, true);
      const writeResult = (value) => finish(PX_OK, () => {
        const at = base + PX_RESULT;
        if (resCode === 1) dv.setInt32(at, value | 0, true);
        else if (resCode === 2) {
          let b;
          try {
            b = typeof value === 'bigint' ? value : BigInt(value);
          } catch {
            b = BigInt(Math.trunc(Number(value) || 0));
          }
          dv.setBigInt64(at, b, true);
        }
        else if (resCode === 3) dv.setFloat32(at, Number(value), true);
        else if (resCode === 4) dv.setFloat64(at, Number(value), true);
      });
      const out = fn(...args);
      if (out && typeof out.then === 'function') {
        out.then(writeResult,
          (err) => fail(err && err.message ? err.message : String(err)));
      } else {
        writeResult(out);
      }
    } catch (err) {
      fail(err && err.message ? err.message : String(err));
    }
  }

  _onWorkerMessage(tid, msg) {
    const R = this._real;
    if (!R || !msg || typeof msg !== 'object') return;
    switch (msg.type) {
      case 'io': {
        const bytes = msg.bytes instanceof Uint8Array
          ? msg.bytes : new Uint8Array(msg.bytes);
        if (msg.stream === 'err') this._byteIO.err(bytes);
        else this._byteIO.out(bytes);
        break;
      }
      case 'thread-spawn': {
        const spawn = {
          tid: msg.threadId, slot: msg.slot, arg: msg.arg,
          recordAddr: msg.recordAddr, regions: msg.regions,
          keyArrayAddr: msg.keyArrayAddr,
        };
        if (R.loadsInFlight > 0) { R.spawnQueue.push(spawn); break; }
        this._spawnWorker(spawn.tid, this._bootData(spawn.tid,
          { kind: 'start', slot: spawn.slot, arg: spawn.arg },
          { recordAddr: spawn.recordAddr, regions: spawn.regions,
            keyArrayAddr: spawn.keyArrayAddr }),
          { recordAddr: spawn.recordAddr });
        break;
      }
      case 'thread-exit': {
        const w = R.workers.get(tid);
        if (w) w.alive = false;
        if (tid === 1) R.mainExited = true;
        if (w && tid !== 1) {
          w.exited = true;
          // Reap (§6.6): a detached thread is reaped at its
          // exit; a joinable one when the joiner's reap note
          // arrives. The two messages come from different
          // workers and race, so either may land first.
          const detached = w.recordAddr &&
            this._readI32(w.recordAddr + TR_DETACHED) !== 0;
          if (detached || w.reapAsked) this._reapRealThread(tid);
        }
        // Rule 3: the main thread pthread_exited and every
        // other thread has since exited.
        if (R.mainRun && R.mainExited) {
          let anyAlive = false;
          for (const o of R.workers.values()) if (o.alive) anyAlive = true;
          if (!anyAlive) this._settleMainRun({ type: 'all-exited' });
        }
        break;
      }
      case 'thread-reap': {
        // A join has taken the thread's exit value (or a
        // detach found it already exited): the record may go
        // once the exit itself has been seen.
        const w = R.workers.get(msg.threadId);
        if (w && msg.threadId !== 1) {
          w.reapAsked = true;
          if (w.exited) this._reapRealThread(msg.threadId);
        }
        break;
      }
      case 'host-call': {
        this._realHostCall(msg);
        break;
      }
      case 'main-returned':
        this._settleMainRun({ type: 'entry', result: msg.result });
        break;
      case 'process-exit':
        this._settleMainRun({ type: 'exit', code: msg.code | 0 });
        break;
      case 'thread-fault':
        this._settleMainRun({
          type: 'fault',
          error: new Error(`tinyc: thread ${tid}: ${msg.message}`),
        });
        break;
      case 'dlopen-request':
        void this._realGuestLoad(msg);
        break;
      case 'net-request':
        void this._serveNetRequest(tid, msg);
        break;
      case 'dlclose-note': {
        const record = this._handles.get(msg.handle);
        if (record) {
          try { this._dlclose(msg.handle, null); } catch { /* accounting only */ }
        }
        break;
      }
      case 'call-done': {
        const waiter = R.callWaiters.get(msg.seq);
        if (waiter) {
          R.callWaiters.delete(msg.seq);
          if (msg.ok) waiter.resolve(msg.value);
          else waiter.reject(new TinycDylinkError(msg.message));
        }
        break;
      }
      default:
        break;
    }
  }

  _runMainModuleSync(bytes, options = {}) {
    if (this._main) {
      throw new TinycDylinkError('tinyc: this process already has a main module');
    }
    if (this._modules.size > 0) {
      throw new TinycDylinkError(
        'tinyc: a main module must be the first module loaded into a process');
    }
    const canonical = canonicalModulePath(options.path ?? '/a.out', '/');
    const lib = libraryFromBytes(canonical, bytes);
    this._libraries.set(canonical, lib);
    const record = this._loadModule(canonical, {
      flags: RTLD_GLOBAL | RTLD_NOW, isMain: true, lib,
    });
    this._main = record;
    this._holder.instance = record.instance;
    const exports = record.instance.exports;
    let result;
    try {
      if (options.entry !== undefined) {
        const fn = exports[options.entry];
        if (typeof fn !== 'function') {
          throw new TinycDylinkError(
            `tinyc: main module does not export "${options.entry}"`);
        }
        result = fn(...(options.callArgs ?? []));
      } else if (typeof exports._start === 'function') {
        exports._start();
        result = { exitCode: 0 };
      } else if (typeof exports.main === 'function') {
        result = { exitCode: this._callMain(record, options) };
      } else {
        throw new TinycDylinkError(
          'tinyc: main module exports neither _start nor main');
      }
    } catch (err) {
      if (err instanceof WasiExit || err instanceof ShimExit) {
        result = { exitCode: err.exitCode };
      } else {
        this._teardown();
        throw err;
      }
    }
    this._teardown();
    if (this._io) flushIO(this._io);
    return result;
  }

  /** Build the (argc, argv) pair for a main entry in the
   *  process's memory. */
  _mainArgv(options) {
    const args = (options.args ?? this._args).map(String);
    const strBytes = args.map((a) => textEncoder.encode(a + '\0'));
    const total = strBytes.reduce((n, b) => n + b.length, 0) + (args.length + 1) * 4;
    const block = this._reserveStatic(total, 4);
    const m = new Uint8Array(this.memory.buffer);
    const dv = new DataView(this.memory.buffer);
    let sp = block + (args.length + 1) * 4;
    args.forEach((a, i) => {
      dv.setUint32(block + i * 4, sp, true);
      m.set(strBytes[i], sp);
      sp += strBytes[i].length;
    });
    dv.setUint32(block + args.length * 4, 0, true);
    return { argc: args.length, argv: block };
  }

  _callMain(record, options) {
    const { argc, argv } = this._mainArgv(options);
    return record.instance.exports.main(argc, argv);
  }

  /** End the process: finalize every loaded module in reverse
   *  load order with the reserved flag set (process ending). */
  _teardown() {
    if (this._ended) return;
    this._ended = true;
    for (let i = this._loadOrder.length - 1; i >= 0; i--) {
      const rec = this._loadOrder[i];
      if (rec.state !== 'loaded') continue;
      rec.state = 'closed';
      try {
        rec.instance.exports.__tinyc_dylink_fini(rec.handle, 1);
      } catch { /* a trapping finalizer cannot stop teardown */ }
    }
  }

  dispose() {
    if (this.threadTier === 'real') {
      for (const { worker } of this._real.workers.values()) {
        try { worker.terminate(); } catch { /* already gone */ }
      }
      this._real.workers.clear();
    }
    this._teardown();
  }
}

/** Create a standalone dylink process (no Tinyc instance):
 *  libraries resolve through options.readModule and retrieval
 *  from options.baseUrl. See TinycProcess for the options. */
function createProcess(options = {}) {
  return new TinycProcess(options);
}

// ---------------------------------------------------------------------
// Loading
// ---------------------------------------------------------------------

// Per-target native module cache: a target's module is loaded at
// most once, and only when an instance of that target is actually
// requested.
const targetModuleCache = new Map();

/** Targets whose native module has been loaded through the
 *  per-target loader (loadModule or the shipped envelope files). */
export function getLoadedTargets() {
  return [...targetModuleCache.keys()];
}

export function clearTargetModuleCache() {
  targetModuleCache.clear();
}

/* The compiler module from its asset envelope, retrieved through
 * the transport. */
async function createModuleFromAssetEnvelope(transport, envelopeUrl, target, io, key = `tcc-${target}`) {
  const asset = await retrieveAsset(transport, envelopeUrl, key);
  return buildModuleFromAsset(asset, envelopeUrl, target, io);
}

/** Build the compiler module from an asset envelope's payload —
 *  the one build path, shared by the transport retrieval and by
 *  the loadModule hook: the envelope registers the glue source
 *  text and the module bytes; the factory is built by importing
 *  the glue source from a blob URL (a module script cannot be
 *  imported from a file: page, and the envelope itself is a
 *  classic script, not a module), and the module bytes are handed
 *  to the factory directly, so the glue never fetches. */
async function buildModuleFromAsset(asset, envelopeUrl, target, io) {
  if (!asset || typeof asset.glue !== 'string' || typeof asset.wasm !== 'string') {
    throw new TinycError(
      `tinyc: asset envelope at ${envelopeUrl} carries no compiler module for target "${target}"`);
  }
  let factory;
  const blobUrl = URL.createObjectURL(
    new Blob([asset.glue], { type: 'text/javascript' }));
  try {
    factory = (await import(/* @vite-ignore */ blobUrl)).default;
  } catch (err) {
    if (asset.flavor === 'opfs') {
      /* The OPFS flavor's pthread workers load the glue from its
       * own URL (see build-asset-envelopes.mjs); only the blob
       * import gives them a URL that resolves. A loader that
       * refuses blob: URLs cannot host the flavor — fail here so
       * the caller falls back to the plain envelope. */
      throw new TinycError(
        `tinyc: cannot build the compiler factory from ${envelopeUrl}: ${err.message}`);
    }
    /* Some module loaders (Node's) refuse blob: URLs; a data: URL
     * carries the same source there. */
    try {
      const dataUrl = 'data:text/javascript;base64,' +
        bytesToBase64(textEncoder.encode(asset.glue));
      factory = (await import(/* @vite-ignore */ dataUrl)).default;
    } catch (err2) {
      throw new TinycError(
        `tinyc: cannot build the compiler factory from ${envelopeUrl}: ${err2.message}`);
    }
  } finally {
    /* The OPFS flavor's blob stays alive for the module's
     * lifetime: its pthread workers load the glue from the blob
     * URL (import.meta.url) whenever a thread spawns. */
    if (asset.flavor !== 'opfs') URL.revokeObjectURL(blobUrl);
  }
  if (typeof factory !== 'function') {
    throw new TinycError(
      `tinyc: compiler glue in ${envelopeUrl} does not default-export a module factory`);
  }
  const wasmBytes = base64ToBytes(asset.wasm);
  const native = await factory({
    print: (text) => io.out(text + '\n'),
    printErr: (text) => io.err(text + '\n'),
    /* The glue's own instantiation override: it hands us the
     * import object and takes the instance back, so the module
     * bytes come from the envelope and the glue never fetches.
     * The callback takes the module as well as the instance:
     * pthread builds post the compiled module to their workers,
     * and without it they cannot start. */
    instantiateWasm: (imports, success) => {
      WebAssembly.instantiate(wasmBytes, imports).then(
        ({ instance, module }) => success(instance, module));
      return {};
    },
    locateFile: (path, prefix) => prefix + path,
  });
  installFdWriteFile(native);
  return native;
}

/** Write module-FS files through the fd calls (FS.open with
 *  'w', FS.write, FS.close) instead of the FS.writeFile the
 *  WasmFS build provides. That writeFile — Emscripten 3.1.64's
 *  _wasmfs_write_file — treats the write's byte count as an
 *  error code and returns early on any non-empty write, without
 *  closing the file: every file written through it stays open
 *  for the life of the module instance. On the OPFS backend an
 *  open file holds its sync access handle, which locks the file
 *  against removal and against later opens from any context, so
 *  the mirror's replace writes and the OPFS probe corrupt and
 *  fail on any file an instance has written before. The fd
 *  calls go through the module's file table, whose close
 *  releases the file, and 'w' truncates, so a write through
 *  them leaves the file holding exactly the given bytes and
 *  fully closed. Applied to every module the package builds,
 *  at the one construction site; a module whose FS lacks the
 *  fd calls keeps its writeFile untouched. */
function installFdWriteFile(native) {
  const FS = native && native.FS;
  if (!FS || typeof FS.writeFile !== 'function' ||
      typeof FS.open !== 'function' ||
      typeof FS.write !== 'function' ||
      typeof FS.close !== 'function') {
    return;
  }
  FS.writeFile = (path, data) => {
    let bytes;
    if (typeof data === 'string') {
      bytes = textEncoder.encode(data);
    } else if (data instanceof Uint8Array) {
      bytes = data;
    } else if (data instanceof ArrayBuffer || ArrayBuffer.isView(data)) {
      bytes = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    } else {
      bytes = Uint8Array.from(data);
    }
    const stream = FS.open(path, 'w');
    try {
      let offset = 0;
      while (offset < bytes.length) {
        const written = FS.write(
          stream, bytes, offset, bytes.length - offset, offset);
        if (!(written > 0)) {
          throw new TinycError(
            `tinyc: writing ${path} in the module filesystem failed`);
        }
        offset += written;
      }
    } finally {
      FS.close(stream);
    }
  };
}

/** The loadModule hook's half of module loading: the hook returns
 *  the envelope's content — its text, or its bytes as a Uint8Array
 *  or ArrayBuffer — and the package parses the envelope and builds
 *  the module from it through the same parse and build code as a
 *  directly retrieved envelope. Anything else the hook returns (a
 *  built module object above all) is rejected by name: a module
 *  can only be supplied as envelope content. */
async function buildModuleFromHookContent(content, envelopeUrl, target, io) {
  let text;
  if (typeof content === 'string') {
    text = content;
  } else if (content instanceof ArrayBuffer || ArrayBuffer.isView(content)) {
    text = textDecoder.decode(content);
  } else {
    throw new TinycError(
      `tinyc: the loadModule hook for target "${target}" returned ` +
      `${content === null ? 'null' : typeof content}; it must return the ` +
      `asset envelope's content — the envelope file's text or its bytes — ` +
      `and the package builds the module from it`);
  }
  const asset = parseAssetEnvelopeText(text, envelopeUrl);
  return buildModuleFromAsset(asset, envelopeUrl, target, io);
}

async function loadTargetModule(target, options, io) {
  const cached = targetModuleCache.get(target);
  if (cached) return cached;
  const files = targetModuleFiles(target);
  const promise = (async () => {
    if (typeof options.loadModule === 'function') {
      const envelopeUrl = assetUrl(files.envelopeFile, options.baseUrl);
      const content = await options.loadModule(target, {
        ...files,
        envelopeUrl,
      });
      return buildModuleFromHookContent(content, envelopeUrl, target, io);
    }
    /* The compiler's own bytes go through the §14 transport like
     * every other byte the package loads from its origin: the
     * compiler asset envelope is the only shipped form — under
     * fetch it is read as text and parsed, under the script
     * transport it is injected and read back from the registry,
     * and either way the module is built from the envelope's glue
     * text and bytes. (The loadModule hook above replaces this
     * retrieval: the caller returns the same envelope's content
     * and the package builds the module from it.) */
    const transport = createTransport(options.transport);
    /* In a context that can host it, the OPFS flavor envelope
     * (tcc-<target>-opfs.tinyc.js) is tried first: it is the
     * build whose module filesystem can serve the /opfs mount
     * (see the WasmFS OPFS mount section below). Any failure —
     * the envelope absent or unparseable, or the module itself
     * failing to start — falls back to the plain envelope, whose
     * instances report the memory backend. */
    if (opfsFlavorCapableContext()) {
      try {
        const flavorUrl = assetUrl(
          `tcc-${target}-opfs.tinyc.js`, options.baseUrl);
        return await createModuleFromAssetEnvelope(
          transport, flavorUrl, target, io, `tcc-${target}-opfs`);
      } catch {
        /* fall through to the plain envelope */
      }
    }
    const envelopeUrl = assetUrl(files.envelopeFile, options.baseUrl);
    return createModuleFromAssetEnvelope(transport, envelopeUrl, target, io);
  })();
  targetModuleCache.set(target, promise);
  promise.catch(() => {
    if (targetModuleCache.get(target) === promise) targetModuleCache.delete(target);
  });
  return promise;
}



/** The sysroot manifest for one target (sysroot-manifests/<target>.json).
 *  All manifests are statically imported with this module (see
 *  SYSROOT_MANIFESTS above), so this never fetches at runtime; the
 *  default target's manifest is also exported as `sysrootManifest`. */
export async function loadSysrootManifest(target = DEFAULT_TARGET) {
  assertKnownTarget(target);
  return SYSROOT_MANIFESTS[target];
}

/** The virtual-FS path of the sysroot content stamp: a small
 *  text file inside the sysroot scope recording the content hash
 *  of the sysroot build that staged the files around it (see
 *  loadSysroot). */
const SYSROOT_STAMP_PATH = '/sysroot/.tinyc-sysroot-stamp';

/** The content hash a retrieved asset payload carries, or null
 *  when it carries none (an envelope or stamp predating the
 *  field). */
function assetContentHash(payload) {
  return payload && typeof payload.contentHash === 'string' && payload.contentHash
    ? payload.contentHash
    : null;
}

async function loadSysroot(instance, sysrootOpt, transportOption) {
  if (!sysrootOpt) return;
  let manifest;
  let baseUrl = './sysroot/';
  let fetchImpl;
  let includeBinaries = false;
  if (sysrootOpt === true) {
    manifest = await loadSysrootManifest(instance.target);
  } else if (Array.isArray(sysrootOpt.includeFiles)) {
    manifest = sysrootOpt; // a bare manifest object
  } else {
    manifest = sysrootOpt.manifest ?? (await loadSysrootManifest(instance.target));
    baseUrl = sysrootOpt.baseUrl ?? baseUrl;
    fetchImpl = sysrootOpt.fetchImpl;
    includeBinaries = Boolean(sysrootOpt.includeBinaries);
  }
  const baseHref = /^[a-z][a-z0-9+.-]*:/i.test(baseUrl)
    ? baseUrl
    : assetUrl(baseUrl);
  const entries = [...(manifest.includeFiles ?? []), ...(manifest.libFiles ?? [])];
  /* The sysroot files are compiler assets: they travel through the
   * §14 transport as one envelope file sitting in the sysroot base
   * directory, next to the files it replaces — under fetch it is
   * read as text and parsed, under the script transport it is
   * injected and read back from the registry, and either way each
   * entry's bytes come out of the envelope, keyed by the entry's
   * manifest source. The envelope is retrieved at most once per
   * load. A fetchImpl handed in by the caller stays authoritative
   * for the fetch side. */
  const transport = createTransport(
    sysrootOpt?.transport ?? transportOption ?? (fetchImpl ? 'fetch' : undefined));
  /* The persisted store outlives the package: a sysroot staged
   * by an earlier build of this target is still in the FS when a
   * newer package loads, and the per-entry existence check in
   * the loop below cannot tell it apart from the current
   * build's — a file the new manifest no longer lists (a library
   * that changed form, say from a dylink unit to a static
   * archive) would stay in the FS and keep resolving, and a
   * changed file would never refresh. The sysroot is therefore
   * stamped with the content hash of the build that staged it:
   * the envelope generator writes the hash into the envelope
   * payload and into a companion stamp file beside it
   * (sysroot-<target>.stamp.tinyc.js), and staging records it in
   * the FS at SYSROOT_STAMP_PATH. When the stamp the deployment
   * serves differs from the recorded one, every file in the
   * sysroot scope is dropped first and the entries below are
   * extracted fresh; files outside /sysroot/ are the user's and
   * are never touched. A deployment serving no stamp (one
   * predating it) keeps the historical per-entry behavior —
   * nothing is dropped — but a fetched envelope's own hash is
   * recorded when the loop below retrieves one, so a deployment
   * that later gains the stamp file compares against the build
   * that actually staged the files. A stamp that cannot be
   * retrieved at all (a failed fetch, a transport without the
   * file) is treated the same as none served. */
  let expectedStamp = null;
  try {
    const stampUrl = new URL(
      `sysroot-${instance.target}.stamp.tinyc.js`, baseHref).href;
    expectedStamp = assetContentHash(await retrieveAsset(
      transport, stampUrl, `sysroot-${instance.target}-stamp`, fetchImpl));
  } catch {
    expectedStamp = null;
  }
  let recordedStamp = null;
  if (instance.fs.hasFile(SYSROOT_STAMP_PATH)) {
    try {
      recordedStamp = textDecoder.decode(
        await instance.fs.readFileAsync(SYSROOT_STAMP_PATH)).trim() || null;
    } catch {
      recordedStamp = null;
    }
  }
  const sysrootStale =
    expectedStamp !== null && recordedStamp !== expectedStamp;
  if (sysrootStale) {
    for (const p of instance.fs.listFiles('/sysroot')) {
      if (p.startsWith('/sysroot/')) instance.fs.removeFile(p);
    }
    // The removals' store deletes are queued; land them before
    // the extraction below writes the same paths back.
    await instance.fs.whenIdle();
  }
  let envelope = null;
  let envelopeUrl = null;
  for (const entry of entries) {
    if (entry.binary && !includeBinaries) continue;
    // Already in the virtual FS — persisted by an earlier load of
    // this target and restored from the store — is not fetched again.
    if (instance.fs.hasFile(entry.path)) continue;
    if (!envelope) {
      envelopeUrl = new URL(
        `sysroot-${instance.target}.tinyc.js`, baseHref).href;
      envelope = await retrieveAsset(
        transport, envelopeUrl, `sysroot-${instance.target}`, fetchImpl);
      if (!envelope || typeof envelope.files !== 'object' || !envelope.files) {
        throw new TinycError(
          `tinyc: asset envelope at ${envelopeUrl} carries no sysroot for target "${instance.target}"`);
      }
    }
    const b64 = envelope.files[entry.source];
    if (typeof b64 !== 'string') {
      throw new TinycError(
        `tinyc: sysroot file "${entry.source}" is missing from the asset envelope at ${envelopeUrl}`);
    }
    await instance.fs.addFile(entry.path, base64ToBytes(b64));
  }
  /* Record the staging build's stamp inside the FS, so the next
   * load can tell this sysroot apart from another build's. The
   * stamp file's hash wins; a fetched envelope's own hash is the
   * same value from the same generator run and stands in when
   * the deployment serves no stamp file. Nothing is recorded
   * when neither is at hand (a deployment predating both), and
   * an already-matching record is left as it is. */
  const stagedStamp = expectedStamp ?? assetContentHash(envelope);
  if (stagedStamp !== null && (sysrootStale || recordedStamp === null)) {
    await instance.fs.addFile(SYSROOT_STAMP_PATH, stagedStamp);
  }
  if (manifest.includeDir) instance.fs.registerIncludeDir(manifest.includeDir);
  for (const dir of manifest.extraIncludeDirs ?? []) {
    instance.fs.registerIncludeDir(dir);
  }
}

// ---------------------------------------------------------------------
// WasmFS OPFS mount
//
// The native module is built with -sWASMFS=1 (see build.sh): its
// filesystem root is the WasmFS memory backend. Before the virtual
// FS is mirrored in, loadTinyc tries to mount the WasmFS OPFS
// backend — the browser's on-disk origin private file system — at
// OPFS_MOUNT_POINT, and reports the outcome as instance.fsBackend.
//
// The backend's file operations are asynchronous JS. They can
// only complete in a module built so the calling thread can wait
// for them: the OPFS flavor build (build.sh with OPFS_FLAVOR=1 —
// pthreads with PROXY_TO_PTHREAD, shipped as the
// tcc-<target>-opfs.tinyc.js envelope), where the operations
// complete through the backend's dedicated proxy worker while
// the caller waits. In the plain build nothing can wait, and the
// backend's first real operation traps. loadTargetModule
// therefore loads the flavor envelope in contexts that can host
// it — a worker in a cross-origin isolated context, which the
// flavor's shared memory requires — and the plain envelope
// everywhere else; a flavor envelope that is absent or fails to
// start falls back to the plain envelope.
//
// The attempt runs only inside a Web Worker: OPFS synchronous
// access handles exist only in workers, and creating the backend
// spawns its proxy worker thread — a spawn whose handshake is
// relayed through the module host thread's JS event loop, so
// creating the backend from the host thread itself (where the
// glue layer's synchronous calls run) deadlocks. In a flavor
// module the mount therefore runs on a module pthread through
// the tinyc_opfs_mount exports of opfs-mount.c, and the glue
// polls for its completion. In a plain module the attempt goes
// through the wasmfs_create_opfs_backend /
// wasmfs_create_directory C API with ccall's async form.
//
// Every failure — not a worker, no OPFS in the browser, a module
// built without the exports, a rejected mount — is silent and
// leaves the memory backend in place; loadTinyc succeeds either
// way. The outcome is memoized per native module (repeat loads
// of a cached module do not mount twice).
//
// A successful mount alone does not prove the backend works: in
// a build with no way to wait for the backend's operations,
// wasmfs_create_directory reports success and the first real
// operation traps. The mount is therefore followed by a
// write/read probe through the same JS FS operations the
// virtual-FS mirror uses (probeOpfsBackend below); only a probe
// whose bytes read back intact lets the instance report 'opfs'.
// A failed probe leaves the mount point in place but unused: the
// instance reports 'memory' and no path is ever rooted under it.
// ---------------------------------------------------------------------

/** Whether this context can host the OPFS flavor module: a Web
 *  Worker (the mount attempt is worker-only) in a cross-origin
 *  isolated context (the flavor is a pthread build; its memory
 *  is shared, which needs SharedArrayBuffer). */
function opfsFlavorCapableContext() {
  return (
    typeof WorkerGlobalScope !== 'undefined' &&
    typeof self !== 'undefined' &&
    self instanceof WorkerGlobalScope &&
    globalThis.crossOriginIsolated === true
  );
}

const OPFS_MOUNT_POINT = '/opfs';
const opfsBackendByModule = new WeakMap();

/* The flavor mount runs on a module pthread and spawns two
 * workers (the mount thread, then the backend's proxy worker)
 * before it can finish; the poll gives it ample room and treats
 * a mount that never finishes as a failed one. */
const OPFS_MOUNT_TIMEOUT_MS = 30000;
const OPFS_MOUNT_POLL_MS = 20;

const OPFS_PROBE_DIR = OPFS_MOUNT_POINT + '/.tinyc-probe';
const OPFS_PROBE_FILE = OPFS_PROBE_DIR + '/probe';
const OPFS_PROBE_BYTES = new Uint8Array([0x74, 0x69, 0x6e, 0x79, 0x63]); // "tinyc"

/** First-use probe of a freshly mounted OPFS backend: create a
 *  directory, write a small file into it and read the bytes back,
 *  through the JS FS API the virtual-FS mirror drives. Returns
 *  true only when every step succeeds and the bytes match. Any
 *  throw — the trap a non-suspending async backend produces on
 *  first use is a catchable RuntimeError at this boundary — and
 *  any mismatch means the backend cannot serve the working set.
 *  The probe directory is removed again on every path, so a
 *  working backend keeps no trace of it. */
function probeOpfsBackend(FS) {
  if (!FS || typeof FS.writeFile !== 'function' ||
      typeof FS.readFile !== 'function') {
    return false;
  }
  try {
    if (typeof FS.mkdirTree === 'function') FS.mkdirTree(OPFS_PROBE_DIR);
    FS.writeFile(OPFS_PROBE_FILE, OPFS_PROBE_BYTES);
    const back = FS.readFile(OPFS_PROBE_FILE);
    if (!back || back.length !== OPFS_PROBE_BYTES.length) return false;
    for (let i = 0; i < OPFS_PROBE_BYTES.length; i++) {
      if (back[i] !== OPFS_PROBE_BYTES[i]) return false;
    }
    return true;
  } catch {
    return false;
  } finally {
    try { FS.unlink(OPFS_PROBE_FILE); } catch { /* not there */ }
    if (typeof FS.rmdir === 'function') {
      try { FS.rmdir(OPFS_PROBE_DIR); } catch { /* not there */ }
    }
  }
}

async function tryMountOpfsBackend(native, bridge) {
  const canMemo =
    native !== null &&
    (typeof native === 'object' || typeof native === 'function');
  if (canMemo) {
    const memo = opfsBackendByModule.get(native);
    if (memo) return memo;
  }
  let result = 'memory';
  try {
    const inWorker =
      typeof WorkerGlobalScope !== 'undefined' &&
      typeof self !== 'undefined' &&
      self instanceof WorkerGlobalScope;
    if (
      bridge.mode === 'emscripten' && inWorker &&
      typeof native._tinyc_opfs_mount === 'function' &&
      typeof native._tinyc_opfs_mount_status === 'function' &&
      typeof native._tinyc_opfs_mount_result === 'function'
    ) {
      /* OPFS flavor module: the mount runs on a module pthread
       * through the opfs-mount.c exports (the backend cannot be
       * created from this thread); poll for its completion, then
       * hold the result to the same probe as any other mount. */
      native._tinyc_opfs_mount();
      const deadline = Date.now() + OPFS_MOUNT_TIMEOUT_MS;
      let finished = false;
      while (!finished) {
        if (native._tinyc_opfs_mount_status() === 2) {
          finished = true;
        } else if (Date.now() >= deadline) {
          break;
        } else {
          await new Promise((resolve) => {
            setTimeout(resolve, OPFS_MOUNT_POLL_MS);
          });
        }
      }
      if (finished && native._tinyc_opfs_mount_result() === 0 &&
          probeOpfsBackend(native.FS)) {
        result = 'opfs';
      }
    } else if (
      bridge.mode === 'emscripten' &&
      typeof native.ccall === 'function' &&
      typeof native._wasmfs_create_opfs_backend === 'function' &&
      typeof native._wasmfs_create_directory === 'function' &&
      inWorker
    ) {
      const backend = await native.ccall(
        'wasmfs_create_opfs_backend', 'number', [], [], { async: true }
      );
      if (backend) {
        const rc = await native.ccall(
          'wasmfs_create_directory', 'number',
          ['string', 'number', 'number'],
          [OPFS_MOUNT_POINT, 0o777, backend],
          { async: true }
        );
        // wasmfs_create_directory returns 0 on success and a
        // negative errno on failure, like mkdir. A mounted backend
        // still has to survive the probe before it is reported.
        if (rc === 0 && probeOpfsBackend(native.FS)) result = 'opfs';
      }
    }
  } catch {
    result = 'memory';
  }
  if (canMemo) opfsBackendByModule.set(native, result);
  return result;
}

/** Load the TinyC WASM module for one target and return a ready
 *  instance. Instances of different targets coexist; each has its
 *  own virtual FS and per-target sysroot.
 *
 *  options:
 *    target       one of SUPPORTED_TARGETS; default "wasm32-wasi".
 *                 Only the wasm32 target can run compiled output in
 *                 the browser; every other target compiles to files.
 *    baseUrl      directory URL the per-target asset envelopes
 *                 resolve against; default is the directory of
 *                 index.mjs (module build) or of tinyc-web.js
 *                 (script bundle)
 *    transport    "auto" | "fetch" | "script": how the package's
 *                 own asset envelopes (the compiler module and the
 *                 sysroot) are retrieved; default "auto" — the
 *                 script transport in a file: context, fetch
 *                 otherwise
 *    loadModule   async loader called with (target, files) that
 *                 returns the target's asset envelope content —
 *                 the envelope file's text, or its bytes as a
 *                 Uint8Array or ArrayBuffer; files carries the
 *                 envelope file name and its resolved URL. The
 *                 package parses the envelope and builds the
 *                 module from it itself, through the same code as
 *                 a directly retrieved envelope; a return value
 *                 that is not envelope content (a built module
 *                 object above all) is rejected. The compiler
 *                 module is only ever obtained from the shipped
 *                 envelope — there is no option to supply a module
 *                 object directly
 *    sysroot      true for this target's bundled manifest, or
 *                 { manifest, baseUrl, fetchImpl, includeBinaries }
 *    fsStore      a custom FsStore instance for the virtual FS
 *                 (see vfs-store.mjs); storeFactory is the function
 *                 form, called with the target. Default: one
 *                 IndexedDB database per target
 *                 ("tinyc-web-fs-<target>"), or the in-memory
 *                 backend where IndexedDB does not exist. The store
 *                 is opened and its persisted index loaded before
 *                 this resolves, so files from an earlier session
 *                 of the same target are already in the index (and
 *                 sysroot files among them are not fetched again
 *                 while the sysroot content stamp recorded with
 *                 them still matches the served sysroot build's;
 *                 on a mismatch the sysroot scope is re-extracted
 *                 — see loadSysroot).
 *    io           { out, err, in } JS functions; default console
 */
/** Internal test seam — not part of the public API. Builds an
 *  instance around a native module the caller already holds.
 *  loadTinyc itself only ever obtains the module from the target's
 *  asset envelope (directly, or through the loadModule hook); the
 *  package's own test suite uses this seam to run against a mock
 *  native module. */
export async function loadTinycWithNative(native, options = {}) {
  const target = options.target ?? DEFAULT_TARGET;
  assertKnownTarget(target);
  const io = normalizeIO(options.io);
  const store = await openFsStore(target, options);
  const fs = new VirtualFS(store);
  const bridge = new NativeBridge(native, io);
  const instance = new Tinyc(bridge, { fs, io, target });

  // === Emscripten FS adaptation point ===
  // First try to mount the WasmFS OPFS backend at /opfs (fail-soft;
  // the outcome lands on instance.fsBackend). The bridge's
  // moduleFsPrefix records where native-side paths are rooted —
  // "/opfs" on success, "" (the memory-backed root) otherwise —
  // and is handed to the mirror so files land where the paths
  // handed to the native module point. Then, if the module carries
  // an FS, mirror the virtual FS into it and keep it in sync on
  // later writes (see VirtualFS.mountTo).
  instance._fsBackend = await tryMountOpfsBackend(native, bridge);
  bridge.moduleFsPrefix =
    instance._fsBackend === 'opfs' ? OPFS_MOUNT_POINT : '';
  if (native && native.FS) await fs.mountTo(native.FS, bridge.moduleFsPrefix);

  await loadSysroot(instance, options.sysroot, options.transport);
  await instance._initLibtcc1();
  return instance;
}

export async function loadTinyc(options = {}) {
  const target = options.target ?? DEFAULT_TARGET;
  assertKnownTarget(target);
  const io = normalizeIO(options.io);
  const native = await loadTargetModule(target, options, io);
  return loadTinycWithNative(native, options);
}

export default loadTinyc;
