// tinyc-web: TinyC (TCC) WebAssembly glue layer.
//
// A TCC build has exactly one code generation target, so the native
// side is one WASM module per target (see build.sh), shipped as one
// asset envelope file tcc-<target>.tinyc.js (the Emscripten glue
// source plus the module bytes as base64; see the transport in
// runtime-core.mjs). loadTinyc() picks the
// module for the requested target from a registry and loads it
// lazily; instances of different targets coexist. This package
// provides, in plain JS:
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
//
// This module holds the compiler surface: loadTinyc, Tinyc,
// TinycState, VirtualFS, sysroot staging. The module-form
// execution machinery the run paths build on — running compiled
// modules, the dylink process machinery, the WASI and libc shim
// layers — lives in runtime-core.mjs; this module builds on it
// and re-exports its names, so the package surface is the union
// of both modules.

import { sysrootManifest, sysrootManifestForTarget } from './sysroot-manifests.mjs';
import { createDefaultShims } from './runtime-shims.mjs';
import { createFileShims } from './runtime-shims-files.mjs';
import { createWasiFileLayer } from './wasi-fd-layer.mjs';
import { MemoryFsStore, openFsStore } from './vfs-store.mjs';
import {
  assetUrl, TinycError, normalizeIO, flushIO, textEncoder, textDecoder,
  normalizeVfsPath, createDefaultByteIO, createWasiShim, canonicalShimKey,
  setShimEntry, shimEntriesOf, createShimContext, jspiAvailable,
  runWasmModule, runWasmModuleSync, libtcc1ExportsFromUnit,
  runStandaloneProduct, textIOToByteIO, instanceFileSystem,
  withProductSysrootView, sha256Hex,
  base64ToBytes, DYLINK_REGISTRY, parseManifestEnvelopes, selectManifest,
  manifestEnvelopeText, evaluateJsModule, manifestToLibrary,
  libraryFromBytes, isDylinkUnit, createTransport, canonicalModulePath,
  libraryNameForms, SIMD_VARIANT_FILES, simdVariantFile, vfsDirname,
  parseImportTypes, makeWrapperFunction, XPORT_ASYNC_SHIMS, TinycProcess,
  createProcess as createProcessCore, isFileOpenImport,
} from './runtime-core.mjs';
import { withFileResolution } from './runtime-shims-files.mjs';

export { MemoryFsStore, IndexedDbFsStore, createFsStore } from './vfs-store.mjs';

// The execution machinery's public names, re-exported from
// runtime-core.mjs: the error classes, the IO and shim
// registries, the dylink constants and the process class.
export {
  TinycError, TinycMissingImportError, TinycDylinkError,
  RTLD_LAZY, RTLD_NOW, RTLD_GLOBAL, RTLD_LOCAL,
  WasiExit, TinycProcess,
  createDefaultIO, normalizeIO, flushIO, normalizeVfsPath,
  registerGlobalShim, registerGlobalShims, unregisterGlobalShim,
} from './runtime-core.mjs';

// Helpers the thread-worker runtime (threads.mjs, entered from
// worker.mjs) builds replicas with. Not part of the public
// embedding surface.
export {
  manifestToLibrary, libraryFromBytes, parseImportTypes,
  makeWrapperFunction, createWasiShim, createShimContext,
  canonicalModulePath, libraryNameForms, evaluateJsModule,
} from './runtime-core.mjs';

// Helpers the runnable JS product runtime (product-core.mjs)
// builds on. Not part of the public embedding surface.
export {
  manifestEnvelopeText, simdVariantFile, base64ToBytes,
  parseManifestEnvelopes,
} from './runtime-core.mjs';

// The shared file resolution (runtime-shims-files.mjs): the
// one local → memory → network read rule every file surface
// resolves through. Re-exported for the package's test
// suites and for the surfaces that adopt it.
export { withFileResolution } from './runtime-shims-files.mjs';
export { isFileOpenImport } from './runtime-core.mjs';

// The module-form execution machinery: entry points that take
// a compiled module's bytes and run them. The machinery lives
// in runtime-core.mjs and is re-exported here; the package's
// own run paths (TinycState.run, Tinyc.callMain,
// Tinyc.runWasmFile, the product runtime, the worker endpoint)
// and the package's test suites build on these; embedders run
// products through the Tinyc instance and state surface
// instead, and take products out as runnable JS bundles
// (Tinyc.exportRunnableJs). Not part of the public embedding
// surface.
export {
  runWasmModule, runWasmModuleSync, runStandaloneProduct,
  libtcc1ExportsFromUnit,
} from './runtime-core.mjs';

/** The package-level process factory: runtime-core's
 *  createProcess with the guest file machinery wired in —
 *  the file layer factories and the shared file resolution —
 *  as this package's own run paths and test suites use it.
 *  (A composed product's runtime wires the same machinery
 *  only when the product's surface reaches it; that
 *  composition is the product entries' business, not this
 *  factory's.) */
export function createProcess(options = {}) {
  return createProcessCore({
    fileSystemResolver: withFileResolution,
    fileLayerFactory: createWasiFileLayer,
    fileShimsFactory: createFileShims,
    ...options,
  });
}
export {
  executeProductBytes,
  writeModuleData, readModuleData, readModuleCString,
};

/** The default target's sysroot manifest (sysroot-manifests/wasm32-wasi.json),
 *  held by the sysroot manifest registry (sysroot-manifests.mjs). */
export { sysrootManifest };


/** Virtual path placed in argv[0] when calling the exported main. TCC
 *  derives its library path from argv[0]; the sysroot is mounted at
 *  /sysroot in the virtual filesystem, so argv[0] points inside it. */
export const VIRTUAL_BIN_PATH = sysrootManifest.binPath;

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
  'x86_64-none': { runnable: false, description: 'x86-64 flat binary image (freestanding, no OS)' },
  'aarch64-none': { runnable: false, description: 'AArch64 flat binary image (freestanding, no OS)' },
  'riscv64-none': { runnable: false, description: 'RISC-V 64 flat binary image (freestanding, no OS)' },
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

export const VFS_CACHE_MAX_ENTRIES = 32;
export const VFS_CACHE_MAX_BYTES = 16 * 1024 * 1024;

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
    this._persistenceErrors = new Map();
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

  /** Persist one staged record, remembering a failure by path.
   *  A file whose store write fails stays staged for the session
   *  (index, content cache and the module FS mirror), and the
   *  record kept here is what lets persistenceError() and the
   *  read paths name that state later instead of the file
   *  silently reading as absent once its bytes leave the cache.
   *  A landed write clears any earlier failure for the path.
   *  The failure itself is rethrown: awaited callers keep their
   *  rejection and queued callers keep the whenIdle() rethrow. */
  async _putRecord(p, record) {
    try {
      await this._store.put(p, record);
      this._persistenceErrors.delete(p);
    } catch (err) {
      this._persistenceErrors.set(p, err);
      throw err;
    }
  }

  /** The store write failure recorded for a path, or null. A
   *  non-null answer means the file is staged for this session
   *  only: best-effort write-back callers (loadServiceImage,
   *  sysroot extraction, file resolution) swallow the write's
   *  rejection by design, and this is where the swallowed
   *  failure stays answered by name. */
  persistenceError(path) {
    return this._persistenceErrors.get(normalizeVfsPath(path)) ?? null;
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
   *  once the content is persisted in the store; a failed write
   *  rejects it and is recorded for persistenceError(). */
  async addFile(path, content) {
    const bytes = contentToBytesSync(content) ?? (await contentToBytes(content));
    const { p, record } = this._stage(path, bytes);
    await this._putRecord(p, record);
  }

  /** Synchronous write: index, cache and the Emscripten mirror are
   *  updated immediately (so the file can be compiled and read back
   *  synchronously); the store write is queued behind any other
   *  queued operations — await whenIdle() for it to land. */
  addFileSync(path, content) {
    const bytes =
      typeof content === 'string' ? textEncoder.encode(content) : content;
    const { p, record } = this._stage(path, bytes);
    this._queueStoreOp(() => this._putRecord(p, record));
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
    await this._putRecord(p, record);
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
      const perr = this._persistenceErrors.get(p);
      if (perr) {
        throw new TinycError(
          `tinyc: ${p} was staged for this session only (its store ` +
          `write failed: ${perr.message ?? String(perr)}) and is not ` +
          `in the in-memory cache; read it with readFileAsync() instead`
        );
      }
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

  /** Read a file's content, warming the content cache, so later
   *  synchronous reads of the same file succeed. The content is
   *  served from the session cache, the persistent store, or —
   *  for a file staged this session whose store write failed —
   *  the module FS mirror _stage copied it into. A file the
   *  index holds but no layer can produce content for fails
   *  with a named error stating that state (and the recorded
   *  store failure, when there is one), never with the
   *  not-present error hasFile contradicts. */
  async readFileAsync(path) {
    const p = normalizeVfsPath(path);
    if (!this.index.has(p)) {
      throw new TinycError(`tinyc: no such file in virtual FS: ${path}`);
    }
    const hit = this._cacheGet(p);
    if (hit) return hit;
    const rec = await this._store.get(p);
    if (rec) {
      this._cachePut(p, rec.bytes);
      return rec.bytes;
    }
    const mirrored = this._readMirror(p);
    if (mirrored) {
      this._cachePut(p, mirrored);
      return mirrored;
    }
    const perr = this._persistenceErrors.get(p);
    if (perr) {
      throw new TinycError(
        `tinyc: ${p} was staged for this session only: its store ` +
        `write failed (${perr.message ?? String(perr)}), and its ` +
        `content is not in the in-memory cache or the module FS ` +
        `mirror; stage or fetch it again to read it`
      );
    }
    throw new TinycError(
      `tinyc: ${p} is in the virtual FS index but its content is ` +
      `unavailable: the persistent store holds no record of it and ` +
      `it is not in the in-memory cache or the module FS mirror; ` +
      `stage or fetch it again to read it`
    );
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
    this._persistenceErrors.delete(p);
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

  /** Read a file back from the mounted native module FS mirror,
   *  where _stage copied it when it was written: the bytes, or
   *  null when no mirror is mounted or the mirror does not hold
   *  the path. This is the read side of the mirror relationship
   *  mountTo/syncFile write through, and the only in-session
   *  copy of a staged file whose store write failed once its
   *  bytes leave the content cache. Presence is probed with
   *  stat when the mirror offers it, for the same reason
   *  Tinyc._readModuleFile probes: readFile on a missing path
   *  abort()s on older WasmFS generations, so a failed read is
   *  never taken for absence — it is thrown here naming the
   *  path and the cause. */
  _readMirror(path) {
    const FS = this._emscriptenFS;
    if (!FS || typeof FS.readFile !== 'function') return null;
    const nativePath = this._nativePath(path);
    if (typeof FS.stat === 'function') {
      try {
        FS.stat(nativePath);
      } catch (err) {
        if (isModuleFsNotPresent(err)) return null;
        throw new TinycError(
          `tinyc: cannot stat ${path} in the native module FS mirror: ` +
          describeModuleFsError(err)
        );
      }
    }
    try {
      return FS.readFile(nativePath);
    } catch (err) {
      if (isModuleFsNotPresent(err)) return null;
      throw new TinycError(
        `tinyc: reading ${path} from the native module FS mirror failed: ` +
        describeModuleFsError(err)
      );
    }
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

/** Where run paths put the compiled product in the virtual FS when
 *  no output path is given: TCC's own default output name, at the
 *  virtual FS root. */
export const DEFAULT_RUN_OUTPUT = '/a.out';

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
 *  the exit code); an exe product — a raw wasm module depending
 *  on no dll — runs synchronously through runWasmModuleSync,
 *  except one that imports the async transport shims or the
 *  file-open imports, which runs through the JSPI path and also
 *  returns a promise. This is the execution half of
 *  TinycState.run(), shared with the worker entry, which runs
 *  products handed over by a main-thread state in 'subprocess'
 *  mode, and with Tinyc.runWasmFile. opts:
 *  { path, args, io (normalized), env, stdin, shims, imports,
 *  entry, callArgs, heapBase, baseUrl } — baseUrl is the
 *  directory the run's file space resolves read misses
 *  against (the shared file resolution in runtime-core.mjs);
 *  the current page's directory when not given. */
/** The file space of a standalone product run made through an
 *  instance: the instance's virtual FS read through the
 *  product sysroot view with an empty unit set. A standalone
 *  module has no loader and no units of its own in its file
 *  space — its shipped form's world carries no /sysroot at
 *  all — so the compiler environment the instance's sysroot
 *  extraction staged is not the product's to see, and its
 *  writes under /sysroot/ stay in the run's own overlay. The
 *  view wraps the caller's base space (the shared file
 *  resolution over the instance FS at both call sites), so
 *  the gate applies before the resolution: a sysroot path is
 *  a plain miss, never a retrieval. */
const NO_LOADED_UNITS = new Set();
function standaloneRunFileSystem(instance, base) {
  return withProductSysrootView(
    base ?? instanceFileSystem(instance), () => NO_LOADED_UNITS);
}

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
      baseUrl: opts.baseUrl,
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
  // An exe product has no _start requirement: the entry is
  // opts.entry when given, else _start, else main(0, 0)
  // when the module exports main — the same entry
  // convention the process layer's exe runner applies
  // (_runStandaloneModule). An exe main has no argv area,
  // so it is called as main(0, 0); a module exporting
  // neither _start nor main keeps the no-_start error from
  // runWasmInstance.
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
    fileSystem: standaloneRunFileSystem(instance,
      withFileResolution(instanceFileSystem(instance),
        { baseHref: opts.baseUrl })),
    fileLayerFactory: createWasiFileLayer,
    fileShimsFactory: createFileShims,
    _instanceShims: instance._shims,
    _libtcc1: instance._libtcc1Exports,
    io: textIOToByteIO(io),
  };
  // An exe product that imports the async transport shims
  // (a guest that links a default library statically calls them
  // directly) cannot run on the synchronous path: the shims'
  // promises would be dropped and their return values read as 0.
  // The file-open imports (env.fopen, wasi path_open) stand on
  // the same terms: their asynchronous variants resolve a read
  // miss through the shared file resolution, which the
  // synchronous path cannot wait for. Where the context has
  // JSPI such a product runs through runWasmModule's JSPI path
  // instead, and this function returns a promise for the same
  // result shape.
  const wasmModule = module instanceof WebAssembly.Module
    ? module : new WebAssembly.Module(module);
  const usesAsyncShims = WebAssembly.Module.imports(wasmModule)
    .some((imp) => (imp.module === 'env' &&
      XPORT_ASYNC_SHIMS.has(imp.name)) ||
      isFileOpenImport(imp.module, imp.name));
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
    await this._writeBackFile(`${destDir}/${name}`, bytes);
    return true;
  }

  // --- The one file resolution rule ------------------------------
  //
  // Every file a compilation consumes resolves through the same
  // legs, in the same order: the local virtual FS first; then
  // the instance's session memory cache (files an earlier
  // retrieval could not write back); then the network, with the
  // base directory standing in for the virtual FS root — the
  // path below the root appended to the base URL (the call's
  // baseUrl, else the instance's, else the package's
  // environment base, through assetUrl). A retrieved file is
  // written back into the virtual FS as the cache for every
  // later read; a failed write-back never fails the retrieval —
  // the bytes stay in the memory cache instead, and a memory
  // hit retries the write-back. The network leg speaks http(s)
  // fetch: under a file: base a plain file has no retrievable
  // form (the script transport carries only files that register
  // a payload — envelopes, units, products — which their own
  // surfaces retrieve), so the leg yields a miss there. Two
  // subtrees are provisioned by their own surfaces and have no
  // page-base leg: /sysroot/ (the sysroot envelope) and /url/
  // (the URL mirrors, whose origin leg _urlTryFetch serves).

  /** The base URL the network leg maps virtual paths against. */
  _fileBaseUrl(opts) {
    return opts.baseUrl ?? this._instance._baseUrl ?? undefined;
  }

  /** Write retrieved bytes into the virtual FS at `path`. A
   *  store failure leaves the bytes in the instance's session
   *  memory cache instead of failing; a landed write evicts
   *  any memory entry for the path. */
  async _writeBackFile(path, bytes) {
    try {
      await this._instance.fs.addFile(path, bytes);
      this._instance._fileMemCache.delete(path);
    } catch {
      this._instance._fileMemCache.set(path, bytes);
    }
  }

  /** Retrieve `url` into the virtual FS at `destPath` through
   *  the network leg: any failure to retrieve (a 404, an
   *  unreachable URL) is a miss, not an error — this leg is a
   *  search leg, and the caller's remaining legs or candidates
   *  still get their turn. Attempts are recorded per (path,
   *  URL) on this state, like _urlTryFetch's, so a miss is
   *  probed once per state. Returns the bytes, or null. */
  async _fetchToVfs(url, destPath, opts) {
    const key = `${destPath}\n${url}`;
    if (this._urlAttempted.has(key)) return null;
    this._urlAttempted.add(key);
    let bytes = null;
    try {
      bytes = await this._urlFetch(url, opts, { soft404: true });
    } catch {
      bytes = null;
    }
    if (!bytes) return null;
    await this._writeBackFile(destPath, bytes);
    return bytes;
  }

  /** Resolve one virtual path to its bytes through the one
   *  resolution rule (see the section head above). Returns the
   *  bytes, or null when no leg yields the file. */
  async _ensureFile(path, opts = {}) {
    const p = normalizeVfsPath(path);
    const fs = this._instance.fs;
    if (fs.hasFile(p)) {
      try {
        return await fs.readFileAsync(p);
      } catch { /* unreadable locally: the later legs still apply */ }
    }
    const mem = this._instance._fileMemCache.get(p);
    if (mem !== undefined) {
      await this._writeBackFile(p, mem);
      return mem;
    }
    if (p.startsWith('/sysroot/') || p.startsWith('/url/')) return null;
    const url = assetUrl(p.slice(1), this._fileBaseUrl(opts));
    if (!/^https?:\/\//i.test(url)) return null;
    return this._fetchToVfs(url, p, opts);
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
   *  the preprocessor's own order. Each candidate path goes
   *  through the one resolution rule: local first, then — for a
   *  directory backed by a URL — that directory's origin, then
   *  the rule's network leg (the candidate's own path mapped
   *  against the base directory). A resolved or newly fetched
   *  path joins the scan queue. */
  async _urlResolveInclude(name, quoted, curDir, queue, opts) {
    const fs = this._instance.fs;
    if (name.startsWith('/')) {
      const p = normalizeVfsPath(name);
      if (fs.hasFile(p)) { queue.push(p); return; }
      if (await this._ensureFile(p, opts)) queue.push(p);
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
      if (await this._ensureFile(p, opts)) { queue.push(p); return; }
    }
    for (const dir of [...this._includePaths, ...this._sysincludePaths]) {
      const p = normalizeVfsPath(`${dir}/${name}`);
      if (fs.hasFile(p)) { queue.push(p); return; }
      const base = this._urlDirUrl(dir);
      if (base && await this._urlTryFetch(base, dir, name, opts)) {
        queue.push(p);
        return;
      }
      if (await this._ensureFile(p, opts)) { queue.push(p); return; }
    }
  }

  /** Resolve everything the given roots include, transitively,
   *  before compilation starts: the roots themselves and every
   *  header they pull in go through the one resolution rule
   *  (local, memory, network), so by the time the synchronous
   *  compilation runs, every file it can open is already in the
   *  virtual FS. Runs on every asynchronous entry point, URL
   *  registrations or not — with everything local it fetches
   *  nothing. */
  async _urlPrefetch(rootPaths, rootText, opts = {}) {
    const fs = this._instance.fs;
    const queue = [];
    const scanned = new Set();
    const scan = async (text, curDir) => {
      for (const inc of scanIncludeLines(text)) {
        await this._urlResolveInclude(inc.name, inc.quoted, curDir, queue, opts);
      }
    };
    if (rootText != null) await scan(rootText, null);
    for (const p of rootPaths) {
      const rp = normalizeVfsPath(p);
      if (!fs.hasFile(rp)) await this._ensureFile(rp, opts);
      queue.push(rp);
    }
    while (queue.length > 0 && scanned.size < 4096) {
      const path = queue.shift();
      if (scanned.has(path)) continue;
      scanned.add(path);
      let bytes;
      try {
        bytes = await fs.readFileAsync(path);
      } catch {
        // A file whose write-back failed lives in the memory
        // cache; its includes still have to be scanned.
        bytes = this._instance._fileMemCache.get(path) ?? null;
        if (!bytes) continue;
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

  /** Compile a source string, resolving its include closure
   *  through the one resolution rule first (see _ensureFile). */
  async compileStringAsync(source, opts = {}) {
    await this._urlPrefetch([], source, opts);
    return this.compileString(source);
  }

  /** Compile a file, resolving the file itself and its include
   *  closure through the one resolution rule first (see
   *  _ensureFile): a file missing from the virtual FS is
   *  retrieved before the synchronous compile reads it. */
  async compileFileAsync(path, opts = {}) {
    const p = normalizeVfsPath(path);
    await this._urlPrefetch([p], null, opts);
    return this.compileFile(p);
  }

  /** Add a library by -l name, resolving it through the one
   *  resolution rule first (per directory, the same file forms
   *  and order the native lookup tries): a name present locally
   *  is left to the native lookup untouched; a missing name is
   *  retrieved into the directory that names it — from the
   *  directory's origin when the directory is URL-backed, and
   *  through the rule's network leg (the candidate's own path
   *  against the base directory) for a plain directory. */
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
      // Retrieve one form into this directory, through the
      // channel the directory's own backing names.
      const retrieve = async (form) => urlDir
        ? this._urlTryFetch(urlDir.url, dir, form, opts)
        : !!(await this._ensureFile(`${dir}/${form}`, opts));
      for (const f of formats) {
        if (await retrieve(f)) {
          satisfied = true;
          // On the wasm target an import library is only the
          // link-time half of the library: its unit file (the
          // dylink envelope the process loads by name) belongs
          // to the same directory, so fetch its name forms too.
          if (f.endsWith('.a') &&
              String(this._instance.target ?? '').includes('wasm32') &&
              !name.startsWith(':')) {
            for (const form of libraryNameForms(`lib${name}`).slice(1)) {
              await retrieve(form);
            }
          }
          break;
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

  /** Asynchronous outputFile: a flat program that references the
   *  service surface fails its link at service image placement
   *  when the image is not staged (round 213: the image is a
   *  separate component, fetched on demand, never part of the
   *  sysroot). When the failure has that shape — the product was
   *  written, the image is missing — the image envelope is
   *  fetched and staged (instance.loadServiceImage) and the link
   *  is retried once on this state; any other failure, and a
   *  failing retry, throws as outputFile does. */
  async outputFileAsync(path) {
    try {
      return this.outputFile(path);
    } catch (e) {
      if (!await this._instance._serviceImagePlacementMiss(path)) throw e;
      await this._instance.loadServiceImage();
      return this.outputFile(path);
    }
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
      baseUrl: options.baseUrl,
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

/** The import names that prove a module reaches for the guest
 *  file machinery — the names the file layer serves (the stdio
 *  file layer in runtime-shims-files.mjs and the WASI fd layer
 *  in wasi-fd-layer.mjs), under env and wasi_snapshot_preview1.
 *  The env set is the stdio file layer's whole entry table:
 *  every name in it is served by that layer alone (the stream
 *  operations included — fclose, fseek and family have no
 *  other server), so a module importing any of them can only
 *  run with the layer composed in. The package's test suite
 *  checks these sets against the layers' own entry tables, so
 *  they cannot drift from the layers they describe. */
const FILE_LAYER_ENV_NAMES = new Set([
  'fopen', 'fclose', 'fflush', 'fseek', 'ftell', 'rewind',
  'fgetpos', 'fsetpos', 'feof', 'ferror', 'clearerr', 'freopen',
  'remove', 'rename', 'stat', 'lstat',
  'opendir', 'readdir', 'closedir', 'fdopen', 'tmpfile', 'tmpnam',
]);
const FILE_LAYER_WASI_NAMES = new Set([
  'path_open', 'path_create_directory', 'path_filestat_get',
  'path_filestat_set_times', 'path_link', 'path_readlink',
  'path_remove_directory', 'path_rename', 'path_symlink',
  'path_unlink_file', 'fd_allocate', 'fd_filestat_get',
  'fd_filestat_set_size', 'fd_pread', 'fd_pwrite', 'fd_readdir',
]);

/** The dlfcn surface under env. A module that can dlopen can
 *  bring in a library at run time whose own surface this walk
 *  cannot see, so dynamic-loading capability counts as a file
 *  reference for composition: the file machinery ships. */
const DYNAMIC_LOADING_ENV_NAMES = new Set([
  'dlopen', 'dlsym', 'dlclose', 'dlerror',
]);

export {
  FILE_LAYER_ENV_NAMES, FILE_LAYER_WASI_NAMES, DYNAMIC_LOADING_ENV_NAMES,
};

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
  for (const body of bodies) {
    let imports;
    try {
      imports = WebAssembly.Module.imports(new WebAssembly.Module(body));
    } catch (err) {
      throw new TinycError(
        `tinyc: exportRunnableJs: the product is neither a ` +
        `dylink unit nor a valid wasm module: ${err.message}`);
    }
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
  // The product's reachable surface, which decides what the
  // one product form is composed of (see Tinyc.exportRunnableJs):
  // every product runs on the process machinery — there is no
  // second form — but a layer ships only when the surface
  // reaches it.
  //
  // usesFileLayer: the guest file machinery (the stdio file
  // layer, the WASI fd layer, the shared file resolution)
  // ships when any module in the closure — the main module
  // and every bundled unit — imports a name that layer
  // serves, or when the product can bring in a module whose
  // surface this walk cannot see: a module importing the
  // dlfcn surface can dlopen a library at run time, and a
  // user side module in the needed list is such a module by
  // construction (the walk does not cross into it, above).
  // A surface with none of these cannot reach a file, and
  // the file machinery does not ship.
  //
  // usesThreads: the thread worker's script ships when any
  // module in the closure imports the pthread surface — the
  // only surface that spawns guest threads.
  let usesFileLayer = needed.length > 0;
  let usesThreads = false;
  for (const body of bodies) {
    const imports = WebAssembly.Module.imports(new WebAssembly.Module(body));
    for (const imp of imports) {
      if (imp.module === 'env' &&
          (FILE_LAYER_ENV_NAMES.has(imp.name) ||
           DYNAMIC_LOADING_ENV_NAMES.has(imp.name))) {
        usesFileLayer = true;
      } else if (imp.module === 'wasi_snapshot_preview1' &&
                 FILE_LAYER_WASI_NAMES.has(imp.name)) {
        usesFileLayer = true;
      }
      if (imp.module === 'env' && imp.name.startsWith('pthread_')) {
        usesThreads = true;
      }
    }
  }
  return {
    bundled: [...bundled].map(([file, unitBytes]) => ({ file, bytes: unitBytes })),
    needed,
    usesFileLayer,
    usesThreads,
  };
}

// ---------------------------------------------------------------------
// Instance
// ---------------------------------------------------------------------

export class Tinyc {
  constructor(bridge, { fs, io, target = DEFAULT_TARGET, baseUrl = null }) {
    this._bridge = bridge;
    this.fs = fs;
    // The directory URL this instance's assets were loaded
    // from (loadTinyc's baseUrl option); the file resolution
    // rule's network leg maps virtual paths against it. Null
    // leaves the choice to assetUrl's environment base.
    this._baseUrl = baseUrl;
    // Session memory cache of dylink library units whose
    // write-back into the virtual FS failed: canonical path ->
    // unit-file envelope text. Every process of this instance
    // shares it (see TinycProcess._libraryMemCache); an entry
    // exists only while the virtual FS does not hold the unit.
    this._libraryMemCache = new Map();
    // Session memory cache of plain files fetched by the file
    // resolution rule (TinycState._ensureFile) whose write-back
    // into the virtual FS failed: path -> bytes. The memory leg
    // of the same rule, beside the library cache above; an
    // entry is evicted when a retried write-back lands.
    this._fileMemCache = new Map();
    this._io = io;
    this.target = target;
    // The sysroot / transport options loadTinyc was called with,
    // recorded by loadTinycWithNative: loadServiceImage resolves
    // the service image envelope against the same base as the
    // sysroot envelopes (round 213).
    this._sysrootOpt = null;
    this._transportOpt = null;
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
      return {
        runtime: options.runtime, runtimeNoFile: options.runtime,
        threadWorker: null, threadWorkerNoFile: null,
      };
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
      runtimeNoFile: typeof asset.runtimeNoFile === 'string'
        ? asset.runtimeNoFile : asset.runtime,
      threadWorker: typeof asset.threadWorker === 'string'
        ? asset.threadWorker : null,
      threadWorkerNoFile: typeof asset.threadWorkerNoFile === 'string'
        ? asset.threadWorkerNoFile : null,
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
   *  identity, decided at link time as two independent
   *  attributes: exe (the product may be entered as a
   *  program) and dll (it may be loaded as a library). A main
   *  product carries exe, a side module dll, and either
   *  linked with -rdynamic carries both — one file usable in
   *  both roles, the way a native -rdynamic executable is
   *  both a program and a loadable library. The runtime
   *  judges each use by the attribute it needs: run()
   *  refuses a product without the exe attribute by name and
   *  refuses any product whose module exports no main;
   *  loading as a library (a needed entry, a guest's dlopen,
   *  the host's TinycProduct.dlopen) refuses a product
   *  without the dll attribute by name and never enters a
   *  loaded module's main — a load runs initializers only.
   *
   *  The runtime a product carries is one form — the process
   *  runtime, the same machinery that runs products in this
   *  package — composed by the product's own reachable
   *  surface (see runnableProductUnits): the guest file
   *  machinery is wired into it only when the surface reaches
   *  files, and the thread worker's script text is registered
   *  only when the surface reaches the pthread surface. What
   *  a product carries is what its own function explains;
   *  there is no second, reduced runtime form.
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
    if (!isDylinkUnit(bytes)) {
      // Products leave the linker as dylink units — a main
      // module or a side module — and this export composes
      // those, only. A raw wasm module is not a product: it
      // carries no manifest, no recorded identity and no
      // needed list to compose from. (Running such a module
      // is the module run paths' business, not this export's.)
      throw new TinycError(
        `tinyc: exportRunnableJs: "${p}" is not a dylink unit: ` +
        `a compiled product leaves the linker as a dylink main ` +
        `module or side module, and only those compose into ` +
        `the runnable JS product form`);
    }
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
    const { runtime, runtimeNoFile, threadWorker, threadWorkerNoFile } =
      await this._runnableRuntime(options);
    const name = fileName
      .replace(/\.tinyc\.js$/, '').replace(/\.wasm$/, '');
    // The product's identity, as the link recorded it in the
    // unit's manifest: two independent attributes — exe (the
    // product may be entered as a program) and dll (it may be
    // loaded as a library); a main module carries exe, a side
    // module dll, and -rdynamic records both. The runtime
    // judges both uses — run() and dlopen — by these recorded
    // attributes, never by the file's posture alone.
    const meta = libraryFromBytes(p, bytes).meta;
    const descriptor = {
      name,
      fileName,
      needed: units.needed,
      bundled: units.bundled.map((u) => u.file),
      wasmBase64: bytesToBase64(bytes),
      exe: !!meta.exe,
      dll: !!meta.dll,
    };
    // One product form, composed by the product's own
    // reachable surface (runnableProductUnits): the runtime is
    // the process runtime in both compositions — the file
    // machinery (the guest file layers and the shared file
    // resolution) is wired into it only when the surface
    // reaches files, and the thread worker's script is
    // registered only when the surface reaches the pthread
    // surface that spawns it (in the matching composition).
    const runtimeText = units.usesFileLayer ? runtime : runtimeNoFile;
    let out = runtimeText.endsWith('\n') ? runtimeText : `${runtimeText}\n`;
    if (units.usesThreads) {
      const workerText = units.usesFileLayer
        ? (threadWorker ?? threadWorkerNoFile)
        : (threadWorkerNoFile ?? threadWorker);
      if (workerText !== null && workerText !== undefined) {
        out += `;TinycProduct.registerThreadWorker(` +
          `${JSON.stringify(workerText)});\n`;
      }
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
   *  runs through the one execution path the other run entry
   *  points use (executeProductBytes): a dylink unit runs as
   *  a process's main module — the call returns a promise of
   *  the exit code, like TinycState.run — and an exe module
   *  (a raw wasm module depending on no dll) runs on that
   *  path's exe branch: synchronously, except one importing
   *  the async transport shims, which runs through the JSPI
   *  path and returns a promise for the same result. The shim
   *  stack is exactly the one "-run" uses: default libc
   *  shims, package-global shims, this instance's registered
   *  shims, then options.shims and options.imports. options:
   *  { args, entry, callArgs, env, imports, shims, stdin,
   *  heapBase, io } — args defaults to [path], and the path
   *  itself is the program name the product sees; io is a text
   *  IO partial (default: this instance's IO). Entry resolution
   *  follows the same convention as the other run paths
   *  (executeProductBytes, _callMainRun): an explicit entry
   *  wins; a module exporting _start runs there; an exe
   *  product exporting main but no _start runs at main(0, 0) —
   *  it has no argv area. Returns the exit code for a _start
   *  module, main's return value for such an exe product, or
   *  the named entry's return value. */
  runWasmFile(path, options = {}) {
    const p = normalizeVfsPath(path);
    const bytes = this._exportFileRaw(p);
    const io = normalizeIO(options.io, this._io);
    const argv = options.args ?? [p];
    const result = executeProductBytes(this, bytes, {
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
      baseUrl: options.baseUrl,
    });
    if (isDylinkUnit(bytes)) return result;
    // The exe branch settles with the entry's return value or
    // an {exitCode} shape (already unwrapped by
    // executeProductBytes); this entry point's contract is the
    // number itself, or 0 for any other settled shape.
    const settle = (r) => (typeof r === 'number' ? r : 0);
    return result instanceof Promise ? result.then(settle) : settle(result);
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
        baseUrl: options.baseUrl,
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
      fileSystem: standaloneRunFileSystem(this,
        withFileResolution(instanceFileSystem(this),
          { baseHref: options.baseUrl })),
      fileLayerFactory: createWasiFileLayer,
      fileShimsFactory: createFileShims,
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
    // The asynchronous entry point always prepares through the
    // one resolution rule — URL arguments are materialized, and
    // plain file arguments and -l names that are missing locally
    // are retrieved the same way (see _urlPrefetch and
    // addLibraryAsync); with everything local the preparation
    // fetches nothing and the invocation proceeds exactly as
    // callMain's.
    const fetchOpts = {
      ...(options.fetchImpl ? { fetchImpl: options.fetchImpl } : {}),
      ...(options.baseUrl ? { baseUrl: options.baseUrl } : {}),
    };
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
      const rc = this.callMain(out, options);
      if (rc === 0) return rc;
      /* Round 213: a flat link that references the service
       * surface fails only at service image placement when the
       * image is not staged. When the failure has that shape,
       * fetch the image envelope and run the compile once more;
       * any other failure keeps its exit code. */
      let outPath = DEFAULT_RUN_OUTPUT;
      for (let i = 0; i < out.length; i++) {
        if (out[i] === '-o' && i + 1 < out.length) outPath = out[i + 1];
        else if (out[i].startsWith('-o') && out[i].length > 2) {
          outPath = out[i].slice(2);
        }
      }
      if (!await this._serviceImagePlacementMiss(outPath)) return rc;
      await this.loadServiceImage();
      return this.callMain(out, options);
    } finally {
      state.delete();
    }
  }

  /** Fetch and stage this target's service pair (round 213;
   *  round 236 makes the content a pair). The pair — the peer
   *  service image and its partition plan — is a separate
   *  component: its own envelope, svcimg-<target>.tinyc.js,
   *  served from the same base as the sysroot envelopes, and
   *  loaded only when a flat program actually references the
   *  service surface: loadSysroot never fetches it. The
   *  asynchronous compile entry points
   *  (TinycState.outputFileAsync, Tinyc.callMainAsync) call
   *  this automatically when a link fails at pair placement;
   *  calling it directly stages the pair ahead of a
   *  synchronous compile. Returns true when the pair was
   *  fetched, false when it was already staged. Targets
   *  without a service pair (every non-flat target) throw a
   *  named error. */
  async loadServiceImage() {
    const manifest = sysrootManifestForTarget(this.target);
    const pair = [manifest?.serviceImage, manifest?.servicePlan];
    if (!pair[0] || !pair[1]) {
      throw new TinycError(
        `tinyc: target "${this.target}" has no service image; ` +
        'only the flat (-none) targets carry one');
    }
    if (pair.every((e) => this.fs.hasFile(e.path))) return false;
    /* Resolve the envelope against the same base, transport and
     * fetch implementation the instance's sysroot was loaded
     * with (see loadSysroot for the option shapes). */
    let baseUrl = './sysroot/';
    let fetchImpl;
    let transportOpt;
    const opt = this._sysrootOpt;
    if (opt && typeof opt === 'object' && !Array.isArray(opt.includeFiles)) {
      baseUrl = opt.baseUrl ?? baseUrl;
      fetchImpl = opt.fetchImpl;
      transportOpt = opt.transport;
    }
    const baseHref = /^[a-z][a-z0-9+.-]*:/i.test(baseUrl)
      ? baseUrl
      : assetUrl(baseUrl);
    const transport = createTransport(
      transportOpt ?? this._transportOpt ?? (fetchImpl ? 'fetch' : undefined));
    const url = new URL(`svcimg-${this.target}.tinyc.js`, baseHref).href;
    const envelope = await retrieveAsset(
      transport, url, `svcimg-${this.target}`, fetchImpl);
    if (!envelope || typeof envelope.files !== 'object' || !envelope.files) {
      throw new TinycError(
        `tinyc: asset envelope at ${url} carries no service image for target "${this.target}"`);
    }
    for (const entry of pair) {
      const b64 = envelope.files[entry.source];
      if (typeof b64 !== 'string') {
        throw new TinycError(
          `tinyc: service file "${entry.source}" is missing from the asset envelope at ${url}`);
      }
      // Write-back is best-effort, as in loadSysroot: the bytes
      // are staged in the session view even if the store write
      // fails. The failure is not silent: the FS records it
      // (fs.persistenceError) and its read paths name it.
      try {
        await this.fs.addFile(entry.path, base64ToBytes(b64));
      } catch { /* staged in the session view */ }
    }
    return true;
  }

  /** Whether a failed flat link plausibly failed only at service
   *  pair placement: the target is a flat target with a service
   *  pair, some file of the pair is not staged, and the product
   *  file exists — placement runs after the product is written,
   *  while a link failure (an unresolved symbol, say) writes no
   *  product. A stale product from an earlier compile to the
   *  same path can produce a false positive; the cost is one
   *  pair fetch and a retry that then fails with the real
   *  error. */
  async _serviceImagePlacementMiss(productPath) {
    if (!this.target.endsWith('-none')) return false;
    const manifest = sysrootManifestForTarget(this.target);
    const pair = [manifest?.serviceImage, manifest?.servicePlan];
    if (!pair[0] || !pair[1]) return false;
    if (pair.every((e) => this.fs.hasFile(e.path))) return false;
    try {
      await this._exportFileRawAsync(productPath);
      return true;
    } catch {
      return false;
    }
  }

  /** Create a dylink process attached to this instance: libraries
   *  resolve in this instance's virtual FS and the instance's
   *  registered shims apply to its modules. */
  createProcess(options = {}) {
    return new TinycProcess({
      fileSystemResolver: withFileResolution,
      fileLayerFactory: createWasiFileLayer,
      fileShimsFactory: createFileShims,
      ...options, tinyc: this,
    });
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

function bytesToBase64(bytes) {
  let bin = '';
  const CHUNK = 0x8000;
  for (let i = 0; i < bytes.length; i += CHUNK) {
    bin += String.fromCharCode(...bytes.subarray(i, i + CHUNK));
  }
  return btoa(bin);
}

function parseManifestEnvelope(text, where) {
  return selectManifest(parseManifestEnvelopes(text, where), where);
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
 *  All manifests are statically imported by the sysroot manifest
 *  registry (sysroot-manifests.mjs), so this never fetches at runtime;
 *  the default target's manifest is also exported as `sysrootManifest`. */
export async function loadSysrootManifest(target = DEFAULT_TARGET) {
  assertKnownTarget(target);
  return sysrootManifestForTarget(target);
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
    // Write-back is best-effort, as everywhere the resolution
    // rule retrieves a file: addFile stages the bytes into the
    // index, the content cache and the module-FS mirror before
    // its store write, so a store failure leaves the file
    // usable for this session and must not fail the load.
    try {
      await instance.fs.addFile(entry.path, base64ToBytes(b64));
    } catch { /* staged in the session view: extraction continues */ }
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
    // Same best-effort write-back as the entries above: the
    // stamp is staged in the session view even if its store
    // write fails, and a later load re-derives it then.
    try {
      await instance.fs.addFile(SYSROOT_STAMP_PATH, stagedStamp);
    } catch { /* staged in the session view */ }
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
 *                 (script bundle). The same base is the file
 *                 resolution rule's network-leg base: a virtual
 *                 path the local FS does not hold is retrieved
 *                 from the URL of the path below the root
 *                 resolved against this directory (see
 *                 TinycState._ensureFile); a per-call baseUrl on
 *                 the asynchronous entry points overrides it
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
  const instance = new Tinyc(bridge, { fs, io, target, baseUrl: options.baseUrl });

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

  instance._sysrootOpt = options.sysroot ?? null;
  instance._transportOpt = options.transport ?? null;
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
