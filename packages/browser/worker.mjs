// tinyc-web worker interface.
//
// Two halves in one file:
//   - Main thread: the TinycWorker class spawns this file as a module
//     Worker and exposes promise-based methods mirroring the direct
//     Tinyc instance's data-carrying surface: compile / runCli /
//     callMainAsync, the virtual-FS operations, product export, and
//     TinycWorkerState proxies for the fine-grained state API.
//     Compilation blocks the WASM module for its whole duration, so
//     anything longer than a snippet belongs here, not on the UI
//     thread.
//   - Worker thread: when this file runs inside a
//     DedicatedWorkerGlobalScope it installs the message handler and
//     never touches the class.
//
// Protocol:  request  { id, type, payload }
//            response { id, ok: true, result } | { id, ok: false, error }
//            io push  { type: 'io', stream: 'out'|'err', text }
// IO callbacks are functions and cannot cross postMessage, so native
// output produced inside the worker is pushed to the main thread as
// 'io' messages and re-dispatched to the io option given to
// TinycWorker (default: console, line-buffered by index.mjs wiring
// on the worker side is raw chunk forwarding).
//
// What cannot cross postMessage is rejected by name on the main
// thread, never silently dropped: constructor options holding
// objects or functions (fsStore, storeFactory, loadModule, a
// sysroot fetchImpl, a custom io.in), unknown option keys, and
// run options carrying functions (io / shims / imports). The state
// API travels as state handles: createState returns an id, the
// worker keeps the TinycState under it, stateCall dispatches a
// fixed whitelist of the state's data-carrying methods, and
// deleteState releases it.

import {
  loadTinyc, normalizeIO, flushIO, executeProductBytes,
  manifestToLibrary, libraryFromBytes, parseImportTypes,
  makeWrapperFunction, createWasiShim, createShimContext,
  canonicalModulePath, libraryNameForms, evaluateJsModule,
  createDefaultIO,
} from './index.mjs';
import { startThreadWorker } from './threads.mjs';
import { createFileShims } from './runtime-shims-files.mjs';

function shimBoundaryError(method) {
  return new Error(
    `tinyc: TinycWorker.${method} cannot work: JS functions cannot cross ` +
    `postMessage, so a shim function cannot be sent to the worker. Pass ` +
    `shimModules: [url, ...] to the TinycWorker constructor instead — each ` +
    `module's default export must be a shim map object ({ name: fn }), which ` +
    `the worker imports and registers on its instance.`
  );
}

// Constructor options whose values are plain data and can be posted
// to the worker. Anything else a loadTinyc caller might pass is
// either named in UNPOSTABLE_OPTIONS (rejected with its reason) or
// unknown (rejected as a likely typo) — never silently ignored.
const TINYC_WORKER_OPTIONS = new Set([
  'workerUrl', 'target', 'sysroot', 'baseUrl', 'transport', 'io', 'shimModules',
]);

const UNPOSTABLE_OPTIONS = {
  fsStore:
    'an FsStore is an object with methods, which cannot cross ' +
    'postMessage. The worker-side instance selects its store ' +
    'itself, with the same defaults as loadTinyc: one IndexedDB ' +
    'database per target, or the in-memory backend where ' +
    'IndexedDB does not exist',
  storeFactory:
    'a factory function cannot cross postMessage. The worker-side ' +
    'instance selects its store itself, with the same defaults ' +
    'as loadTinyc: one IndexedDB database per target, or the ' +
    'in-memory backend where IndexedDB does not exist',
  loadModule:
    'a loader function cannot cross postMessage. The worker loads ' +
    'the package envelopes itself; steer it with the baseUrl and ' +
    'transport options instead',
};

function stdinBoundaryError(where) {
  return new Error(
    `tinyc: ${where} cannot serve a custom io.in: guest stdin ` +
    `reads happen synchronously inside the worker and cannot ` +
    `round-trip to a main-thread function, so stdin in the worker ` +
    `reads as EOF — the default io.in's behavior. Drop the custom ` +
    `in, or pass stdin bytes through the run call's stdin option.`
  );
}

/** Reject an io (partial) whose `in` is a caller-supplied function.
 *  The default stdin survives normalizeIO spreads with its identity
 *  intact (index.mjs keeps one shared function for it), so anything
 *  else under `in` is a custom provider the worker cannot serve. */
function checkWorkerStdin(io, where) {
  if (io && typeof io.in === 'function' && io.in !== createDefaultIO().in) {
    throw stdinBoundaryError(where);
  }
}

function validateTinycWorkerOptions(options) {
  if (options === null || typeof options !== 'object' || Array.isArray(options)) {
    throw new Error('tinyc: TinycWorker options must be an object');
  }
  for (const key of Object.keys(options)) {
    if (Object.hasOwn(UNPOSTABLE_OPTIONS, key)) {
      throw new Error(
        `tinyc: TinycWorker option "${key}" cannot work: ${UNPOSTABLE_OPTIONS[key]}.`);
    }
    if (!TINYC_WORKER_OPTIONS.has(key)) {
      throw new Error(
        `tinyc: TinycWorker got an unknown option "${key}" — supported ` +
        `options are: ${[...TINYC_WORKER_OPTIONS].join(', ')}`);
    }
  }
  if (options.io !== undefined &&
      (options.io === null || typeof options.io !== 'object')) {
    throw new Error('tinyc: TinycWorker option "io" must be an object with out/err functions');
  }
  checkWorkerStdin(options.io, 'the TinycWorker constructor');
  const { sysroot, shimModules } = options;
  if (sysroot && typeof sysroot === 'object' &&
      typeof sysroot.fetchImpl === 'function') {
    throw new Error(
      'tinyc: TinycWorker option "sysroot.fetchImpl" cannot work: a fetch ' +
      'function cannot cross postMessage; the worker loads the sysroot ' +
      'with its own fetch.');
  }
  if (shimModules !== undefined &&
      (!Array.isArray(shimModules) ||
       shimModules.some((u) => typeof u !== 'string'))) {
    throw new Error(
      'tinyc: TinycWorker option "shimModules" must be an array of module URL strings');
  }
}

/** Reject a per-call options object carrying a fetchImpl: fetches
 *  for URL surfaces happen inside the worker, with its own fetch. */
function checkNoFetchImpl(method, opts) {
  if (opts && typeof opts.fetchImpl === 'function') {
    throw new Error(
      `tinyc: TinycWorker.${method} cannot take a fetchImpl option: a ` +
      `fetch function cannot cross postMessage; the worker fetches ` +
      `with its own fetch.`);
  }
}

/** Reject run options that carry functions (io / shims / imports)
 *  or keys the worker protocol does not define. `allowed` lists the
 *  data-carrying keys the caller may use; everything else is named. */
function checkRunOptions(method, options, allowed, unpostable) {
  for (const key of Object.keys(options)) {
    if (Object.hasOwn(unpostable, key)) {
      throw new Error(`tinyc: TinycWorker.${method} cannot take the "${key}" option: ${unpostable[key]}.`);
    }
    if (!allowed.has(key)) {
      throw new Error(
        `tinyc: TinycWorker.${method} got an unknown option "${key}" — ` +
        `supported options are: ${[...allowed].join(', ')}`);
    }
  }
}

const RUN_UNPOSTABLE = {
  io: 'IO functions cannot cross postMessage; guest output already ' +
      'arrives through the TinycWorker io channel',
  shims: 'shim functions cannot cross postMessage; register shims ' +
      'inside the worker through the constructor\'s shimModules option',
  imports: 'import values carry functions, which cannot cross ' +
      'postMessage; register shims inside the worker through the ' +
      'constructor\'s shimModules option',
};

export class TinycWorker {
  constructor(options = {}) {
    validateTinycWorkerOptions(options);
    const { workerUrl, sysroot, target, io, shimModules, baseUrl, transport } = options;
    if (typeof Worker === 'undefined') {
      throw new Error('tinyc: TinycWorker needs the Worker API (browser main thread)');
    }
    this._worker = new Worker(
      workerUrl ?? new URL('./worker.mjs', import.meta.url),
      { type: 'module' }
    );
    // target selects the per-target WASM module inside the worker
    // (default: wasm32-wasi). runCli with "-run" is rejected inside
    // the worker for every non-wasm32 target, by the same glue-layer
    // guard as on the main thread.
    // shimModules: URLs of JS modules whose default export is a
    // shim map; the worker imports them and registers the maps on
    // its instance (functions themselves cannot cross postMessage —
    // see registerShim below).
    // baseUrl / transport steer how the worker-side loadTinyc
    // retrieves the package's asset envelopes; both are plain data
    // and cross as-is, with the same meaning as in loadTinyc.
    this._initPayload = { sysroot, target, shimModules, baseUrl, transport };
    this._io = normalizeIO(io);
    this._pending = new Map();
    this._nextId = 1;
    this._initPromise = null;
    this._info = null;
    this._worker.addEventListener('message', (ev) => this._onMessage(ev.data));
    this._worker.addEventListener('error', (ev) => this._onError(ev));
  }

  /** The module filesystem backend the worker-side instance ended
   *  up with: 'opfs' or 'memory', decided inside the worker by the
   *  same runtime availability rules as a direct loadTinyc (the
   *  OPFS flavor module in a cross-origin isolated worker, the
   *  memory backend on any failure). Undefined until init()
   *  resolves; from then on it reports the actual backend, exactly
   *  the contract of Tinyc.fsBackend on a direct instance. */
  get fsBackend() {
    return this._info?.fsBackend;
  }

  _onMessage(msg) {
    if (!msg || typeof msg !== 'object') return;
    if (msg.type === 'io') {
      const fn = msg.stream === 'err' ? this._io.err : this._io.out;
      fn(msg.text);
      return;
    }
    const entry = this._pending.get(msg.id);
    if (!entry) return;
    this._pending.delete(msg.id);
    if (msg.ok) entry.resolve(msg.result);
    else {
      const err = new Error(msg.error?.message ?? 'tinyc worker error');
      err.name = msg.error?.name ?? 'TinycWorkerError';
      entry.reject(err);
    }
  }

  _onError(ev) {
    const err = new Error(ev.message ?? 'tinyc worker failed');
    for (const entry of this._pending.values()) entry.reject(err);
    this._pending.clear();
  }

  _request(type, payload) {
    const id = this._nextId++;
    return new Promise((resolve, reject) => {
      this._pending.set(id, { resolve, reject });
      this._worker.postMessage({ id, type, payload });
    });
  }

  /** Load the WASM module inside the worker. Idempotent. Resolves
   *  to the worker-side instance's info: { ready, fsBackend,
   *  target, canRun, nativeMode } — the same facts a direct
   *  instance exposes as properties. */
  init() {
    if (!this._initPromise) {
      this._initPromise = this._request('init', this._initPayload)
        .then((info) => {
          this._info = info ?? null;
          return info;
        });
    }
    return this._initPromise;
  }

  /** Replace the IO the pushed native output is dispatched to
   *  (out/err only — a custom in is rejected, as in the
   *  constructor). Mirrors Tinyc.setIO. */
  setIO(partial) {
    checkWorkerStdin(partial, 'TinycWorker.setIO');
    this._io = normalizeIO(partial, this._io);
    return this;
  }

  async compileString(source, opts) {
    await this.init();
    return this._request('compileString', { source: String(source), opts });
  }

  /** content: string (sent as-is) or Uint8Array (sent as ArrayBuffer). */
  async compileFile(path, content) {
    await this.init();
    return this._request('compileFile', { path, content });
  }

  async addFile(path, content) {
    await this.init();
    return this._request('addFile', { path, content });
  }

  /** Fetch a URL into the worker-side virtual FS at path (the
   *  Tinyc.addFileFromUrl surface; the fetch runs inside the
   *  worker, so a fetchImpl option is rejected by name). */
  async addFileFromUrl(path, url, opts = {}) {
    checkNoFetchImpl('addFileFromUrl', opts);
    await this.init();
    return this._request('addFileFromUrl', { path, url: String(url) });
  }

  async registerIncludeDir(path) {
    await this.init();
    return this._request('registerIncludeDir', { path });
  }

  async hasFile(path) {
    await this.init();
    return this._request('hasFile', { path });
  }

  /** The file's bytes from the worker-side virtual FS (store
   *  included, like Tinyc.readFileAsync); rejects by name when the
   *  path is not there. */
  async readFile(path) {
    await this.init();
    return this._request('readFile', { path });
  }

  async readTextFile(path) {
    await this.init();
    return this._request('readTextFile', { path });
  }

  async removeFile(path) {
    await this.init();
    return this._request('removeFile', { path });
  }

  async clearFiles() {
    await this.init();
    return this._request('clearFiles', {});
  }

  async listFiles(prefix = '/') {
    await this.init();
    return this._request('listFiles', { prefix });
  }

  /** Resolve once the worker-side virtual FS's queued store
   *  writes and deletes have landed (Tinyc.whenIdle). */
  async whenIdle() {
    await this.init();
    return this._request('whenIdle', {});
  }

  /** Read a file out of the worker-side virtual FS, store
   *  included — the Tinyc.exportFileAsync surface, including its
   *  module-form gate: on the wasm32 target a compiled product
   *  leaves only as the runnable JS bundle (exportRunnableJs).
   *  Rejects by name when the path is not there, and when a read
   *  genuinely fails, exactly as on a direct instance. */
  async exportFile(path) {
    await this.init();
    return this._request('exportFile', { path });
  }

  /** exportFile as a Blob (built on the main thread from the
   *  exported bytes), mirroring Tinyc.exportBlob. */
  async exportBlob(path, type = 'application/octet-stream') {
    const bytes = await this.exportFile(path);
    return new Blob([bytes], { type });
  }

  /** Export a compiled wasm32 product as a JS product file
   *  (Tinyc.exportRunnableJs): resolves to the file's text.
   *  The options object crosses with the request, so it is
   *  limited to data: a transport or runtime option carrying
   *  functions or live objects cannot cross, and the direct
   *  instance is the surface for those. */
  async exportRunnableJs(path, options) {
    await this.init();
    return this._request('exportRunnableJs', { path, options });
  }

  /** Command-line mode inside the worker; resolves to the exit code. */
  async runCli(args = []) {
    await this.init();
    return this._request('callMain', { args: args.map(String) });
  }

  /** The asynchronous command line (Tinyc.callMainAsync): URL
   *  arguments — include/library directories, input files, zip
   *  packages — are fetched inside the worker before compiling,
   *  so the URL forms runCli's synchronous callMain rejects by
   *  name work here. Resolves to the exit code. */
  async callMainAsync(args = []) {
    await this.init();
    return this._request('callMainAsync', { args: args.map(String) });
  }

  /** Run a standalone product held in the worker-side virtual FS
   *  (Tinyc.runWasmFile): resolves to the entry's return value.
   *  Only data-carrying options cross — args, entry, callArgs,
   *  env, stdin (bytes or string), heapBase; io / shims / imports
   *  are rejected by name. */
  async runWasmFile(path, options = {}) {
    options ??= {};
    checkRunOptions('runWasmFile', options,
      new Set(['args', 'entry', 'callArgs', 'env', 'stdin', 'heapBase']),
      RUN_UNPOSTABLE);
    await this.init();
    return this._request('runWasmFile', {
      path,
      args: (options.args ?? []).map(String),
      entry: options.entry,
      callArgs: options.callArgs,
      env: options.env,
      stdin: options.stdin,
      heapBase: options.heapBase,
    });
  }

  /** Create a fine-grained state inside the worker and return its
   *  main-thread proxy (TinycWorkerState). The worker keeps the
   *  real TinycState under a handle; release it with the proxy's
   *  delete() (or terminate()). */
  async createState() {
    await this.init();
    const { stateId } = await this._request('createState', {});
    return new TinycWorkerState(this, stateId);
  }

  /** Execute compiled product bytes inside the worker (the
   *  execution behind TinycState.run's 'subprocess' mode): the
   *  worker runs them on its own instance, and this resolves to
   *  a status object { kind: 'exited', exitCode }. A guest
   *  failure that kills the worker-side run rejects instead -
   *  the browser has no signal to report. */
  async runProduct(bytes, { args = [], path = 'main.wasm' } = {}) {
    await this.init();
    const result = await this._request('runProduct', {
      bytes: bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes),
      args: args.map(String),
      path,
    });
    return { kind: 'exited', exitCode: result.exitCode };
  }

  /** Shims cannot be registered from the main thread on a
   *  TinycWorker: the function would have to cross postMessage.
   *  Use the constructor's shimModules option instead. */
  registerShim() {
    throw shimBoundaryError('registerShim');
  }

  registerShims() {
    throw shimBoundaryError('registerShims');
  }

  terminate() {
    this._worker.terminate();
    for (const entry of this._pending.values()) {
      entry.reject(new Error('tinyc: worker terminated'));
    }
    this._pending.clear();
  }
}

/** Main-thread proxy for a TinycState living inside a TinycWorker.
 *  Every method returns a promise of the direct method's result.
 *  The data-carrying surface crosses (paths, options strings,
 *  defines, compiles, outputFile, relocate, getSymbol, the URL
 *  surfaces, run with data options); what carries functions does
 *  not: setIO throws by name, and run rejects the io / shims /
 *  imports options and the 'subprocess' mode by name. */
export class TinycWorkerState {
  constructor(worker, stateId) {
    this._worker = worker;
    this._stateId = stateId;
    this._deleted = false;
  }

  async _call(method, args) {
    if (this._deleted) {
      throw new Error(
        `tinyc: TinycWorkerState.${method}: this state has been deleted`);
    }
    return this._worker._request('stateCall', {
      stateId: this._stateId, method, args,
    });
  }

  setLibPath(path) { return this._call('setLibPath', [path]); }
  setOptions(str) { return this._call('setOptions', [String(str)]); }
  addIncludePath(path) { return this._call('addIncludePath', [path]); }
  addSysincludePath(path) { return this._call('addSysincludePath', [path]); }
  addLibraryPath(path) { return this._call('addLibraryPath', [path]); }
  addLibrary(name) { return this._call('addLibrary', [name]); }
  defineSymbol(sym, value = '1') { return this._call('defineSymbol', [sym, value]); }
  undefineSymbol(sym) { return this._call('undefineSymbol', [sym]); }
  setOutputType(type) { return this._call('setOutputType', [type]); }
  addFile(path) { return this._call('addFile', [path]); }
  compileString(source) { return this._call('compileString', [String(source)]); }
  compileFile(path) { return this._call('compileFile', [path]); }
  outputFile(path) { return this._call('outputFile', [path]); }
  relocate() { return this._call('relocate', []); }
  getSymbol(name) { return this._call('getSymbol', [name]); }

  async addIncludePathFromUrl(url, opts = {}) {
    checkNoFetchImpl('addIncludePathFromUrl', opts);
    return this._call('addIncludePathFromUrl', [String(url)]);
  }

  async addSysincludePathFromUrl(url, opts = {}) {
    checkNoFetchImpl('addSysincludePathFromUrl', opts);
    return this._call('addSysincludePathFromUrl', [String(url)]);
  }

  async addLibraryPathFromUrl(url, opts = {}) {
    checkNoFetchImpl('addLibraryPathFromUrl', opts);
    return this._call('addLibraryPathFromUrl', [String(url)]);
  }

  async addFileFromUrl(url, opts = {}) {
    checkNoFetchImpl('addFileFromUrl', opts);
    return this._call('addFileFromUrl', [String(url)]);
  }

  async compileStringAsync(source, opts = {}) {
    checkNoFetchImpl('compileStringAsync', opts);
    return this._call('compileStringAsync', [String(source)]);
  }

  async compileFileAsync(path, opts = {}) {
    checkNoFetchImpl('compileFileAsync', opts);
    return this._call('compileFileAsync', [path]);
  }

  async addLibraryAsync(name, opts = {}) {
    checkNoFetchImpl('addLibraryAsync', opts);
    return this._call('addLibraryAsync', [name]);
  }

  /** Run the compiled program inside the hosting worker (the
   *  direct state's in-process mode, one worker further in).
   *  Data options cross — entry, callArgs, env, stdin, heapBase,
   *  outputPath; io / shims / imports and mode: 'subprocess' are
   *  rejected by name. Resolves to the exit code or the entry's
   *  return value, as TinycState.run does. */
  async run(args = [], options = {}) {
    options ??= {};
    if (options.mode === 'subprocess') {
      throw new Error(
        'tinyc: TinycWorkerState.run cannot take mode "subprocess": the ' +
        'run already executes inside the TinycWorker\'s worker; a nested ' +
        'delegation worker is not part of the worker protocol. Drop the ' +
        'mode — the run is in-process there — or run the product from ' +
        'the main thread with TinycWorker.runProduct.');
    }
    checkRunOptions('run', options,
      new Set(['mode', 'entry', 'callArgs', 'env', 'stdin', 'heapBase', 'outputPath']),
      {
        ...RUN_UNPOSTABLE,
        workerUrl: 'it only selects the worker for a subprocess run, ' +
          'which the worker protocol does not offer (see the mode note)',
      });
    return this._call('run', [args.map(String), {
      entry: options.entry,
      callArgs: options.callArgs,
      env: options.env,
      stdin: options.stdin,
      heapBase: options.heapBase,
      outputPath: options.outputPath,
    }]);
  }

  /** A state's IO is functions; they cannot cross postMessage.
   *  Guest output already arrives through the TinycWorker's io
   *  channel — set it there (constructor or TinycWorker.setIO). */
  setIO() {
    throw new Error(
      'tinyc: TinycWorkerState.setIO cannot work: IO functions cannot ' +
      'cross postMessage. Guest output from states inside the worker ' +
      'arrives through the TinycWorker io channel; set it on the ' +
      'TinycWorker (constructor io option or TinycWorker.setIO).');
  }

  async delete() {
    if (this._deleted) return;
    await this._worker._request('deleteState', { stateId: this._stateId });
    this._deleted = true;
  }

  [Symbol.asyncDispose]() {
    return this.delete();
  }
}

// ---------------------------------------------------------------------
// Worker side
// ---------------------------------------------------------------------

const isDedicatedWorker =
  typeof DedicatedWorkerGlobalScope !== 'undefined' &&
  typeof self !== 'undefined' &&
  self instanceof DedicatedWorkerGlobalScope;

if (isDedicatedWorker) {
  let instancePromise = null;

  const workerIO = {
    out: (text) => self.postMessage({ type: 'io', stream: 'out', text }),
    err: (text) => self.postMessage({ type: 'io', stream: 'err', text }),
    in: () => null,
  };

  async function getInstance(payload) {
    if (!instancePromise) {
      instancePromise = (async () => {
        const opts = {
          io: workerIO,
          sysroot: payload?.sysroot,
          target: payload?.target,
          baseUrl: payload?.baseUrl,
          transport: payload?.transport,
        };
        const instance = await loadTinyc(opts);
        // Shim modules arrive as URLs (functions cannot cross
        // postMessage): import each one and register its default
        // export — a shim map object — on this instance.
        if (Array.isArray(payload?.shimModules)) {
          for (const url of payload.shimModules) {
            const mod = await import(/* @vite-ignore */ url);
            if (mod?.default && typeof mod.default === 'object') {
              instance.registerShims(mod.default);
            }
          }
        }
        return instance;
      })();
    }
    return instancePromise;
  }

  // Fine-grained states hosted for TinycWorkerState proxies:
  // handle id -> TinycState. The ids are this worker's own; a
  // stateCall naming an unknown or released id is an error, by
  // name, never a guess.
  const hostedStates = new Map();
  let nextStateId = 1;

  // The stateCall whitelist: exactly the TinycState methods whose
  // arguments and results are plain data. Anything else — setIO
  // above all — is not dispatched, however it is spelled.
  const STATE_CALLS = {
    setLibPath: (s, a) => s.setLibPath(a[0]),
    setOptions: (s, a) => s.setOptions(a[0]),
    addIncludePath: (s, a) => s.addIncludePath(a[0]),
    addSysincludePath: (s, a) => s.addSysincludePath(a[0]),
    addLibraryPath: (s, a) => s.addLibraryPath(a[0]),
    addLibrary: (s, a) => s.addLibrary(a[0]),
    defineSymbol: (s, a) => s.defineSymbol(a[0], a[1]),
    undefineSymbol: (s, a) => s.undefineSymbol(a[0]),
    setOutputType: (s, a) => s.setOutputType(a[0]),
    addFile: (s, a) => s.addFile(a[0]),
    compileString: (s, a) => s.compileString(a[0]),
    compileFile: (s, a) => s.compileFile(a[0]),
    addIncludePathFromUrl: (s, a) => s.addIncludePathFromUrl(a[0]),
    addSysincludePathFromUrl: (s, a) => s.addSysincludePathFromUrl(a[0]),
    addLibraryPathFromUrl: (s, a) => s.addLibraryPathFromUrl(a[0]),
    addFileFromUrl: (s, a) => s.addFileFromUrl(a[0]),
    compileStringAsync: (s, a) => s.compileStringAsync(a[0]),
    compileFileAsync: (s, a) => s.compileFileAsync(a[0]),
    addLibraryAsync: (s, a) => s.addLibraryAsync(a[0]),
    outputFile: (s, a) => s.outputFile(a[0]),
    relocate: (s) => s.relocate(),
    getSymbol: (s, a) => s.getSymbol(a[0]),
    run: (s, a) => s.run(a[0] ?? [], a[1] ?? {}),
  };

  const handlers = {
    async init(payload) {
      const instance = await getInstance(payload);
      // Report the hosted instance's facts back: fsBackend above
      // all — the instance in here may well run on the OPFS
      // backend (this is the one context that can), and the main
      // thread has no other way to learn which backend it got.
      return {
        ready: true,
        fsBackend: instance.fsBackend,
        target: instance.target,
        canRun: instance.canRun,
        nativeMode: instance.nativeMode,
      };
    },
    async addFile(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      if (typeof payload.content === 'string') {
        return instance.addFileSync(payload.path, payload.content);
      }
      return instance.addFileSync(payload.path, new Uint8Array(payload.content));
    },
    async addFileFromUrl(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.addFileFromUrl(payload.path, payload.url);
    },
    async registerIncludeDir(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.registerIncludeDir(payload.path);
    },
    async hasFile(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.hasFile(payload.path);
    },
    async readFile(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.readFileAsync(payload.path);
    },
    async readTextFile(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.readTextFileAsync(payload.path);
    },
    async removeFile(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.removeFile(payload.path);
    },
    async clearFiles(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.clearFiles();
    },
    async listFiles(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.listFiles(payload.prefix ?? '/');
    },
    async whenIdle(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      await instance.whenIdle();
      return null;
    },
    async exportFile(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.exportFileAsync(payload.path);
    },
    async exportRunnableJs(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.exportRunnableJs(payload.path, payload.options ?? {});
    },
    async compileString(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.compileString(payload.source, payload.opts ?? {});
    },
    async compileFile(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      if (payload.content !== undefined) {
        if (typeof payload.content === 'string') {
          instance.addFileSync(payload.path, payload.content);
        } else {
          instance.addFileSync(payload.path, new Uint8Array(payload.content));
        }
      }
      const state = instance.createState();
      try {
        return state.compileFile(payload.path);
      } finally {
        state.delete();
      }
    },
    async callMain(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.callMain(payload.args ?? []);
    },
    async callMainAsync(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.callMainAsync(payload.args ?? []);
    },
    async runWasmFile(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      return instance.runWasmFile(payload.path, {
        args: payload.args ?? [],
        entry: payload.entry,
        callArgs: payload.callArgs,
        env: payload.env,
        stdin: payload.stdin,
        heapBase: payload.heapBase,
      });
    },
    async createState(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      const state = instance.createState();
      const stateId = nextStateId++;
      hostedStates.set(stateId, state);
      return { stateId };
    },
    async stateCall(payload, payloadInit) {
      await getInstance(payloadInit);
      const state = hostedStates.get(payload.stateId);
      if (!state) {
        throw new Error(
          `tinyc: stateCall for unknown or deleted state id: ${payload.stateId}`);
      }
      const fn = STATE_CALLS[payload.method];
      if (!fn) {
        throw new Error(
          `tinyc: TinycWorkerState method is not part of the worker protocol: ${payload.method}`);
      }
      return fn(state, payload.args ?? []);
    },
    async deleteState(payload, payloadInit) {
      await getInstance(payloadInit);
      const state = hostedStates.get(payload.stateId);
      if (state) {
        hostedStates.delete(payload.stateId);
        state.delete();
      }
      return null;
    },
    async runProduct(payload, payloadInit) {
      const instance = await getInstance(payloadInit);
      const bytes = payload.bytes instanceof Uint8Array
        ? payload.bytes : new Uint8Array(payload.bytes);
      const exitCode = await executeProductBytes(instance, bytes, {
        path: payload.path ?? 'main.wasm',
        args: (payload.args ?? []).map(String),
        io: normalizeIO(workerIO),
      });
      return { exitCode };
    },
  };

  let initPayload = null;
  let threadMode = false;

  self.addEventListener('message', async (ev) => {
    // Thread mode (threads design §5.1): a dylink process's
    // thread worker is booted through this same entry point.
    // Once booted it never returns to compiler duty.
    if (ev.data && ev.data.type === 'tinyc-thread-boot') {
      threadMode = true;
      startThreadWorker(ev.data, {
        manifestToLibrary, libraryFromBytes, parseImportTypes,
        makeWrapperFunction, createWasiShim, createShimContext,
        canonicalModulePath, libraryNameForms, evaluateJsModule,
        fileShimsFactory: createFileShims,
      }, self);
      return;
    }
    if (threadMode) return;
    const { id, type, payload } = ev.data ?? {};
    if (type === 'init') initPayload = payload;
    const handler = handlers[type];
    if (!handler) {
      self.postMessage({
        id, ok: false,
        error: { name: 'TinycWorkerError', message: `unknown message type: ${type}` },
      });
      return;
    }
    try {
      const result = await handler(payload, initPayload);
      flushIO(workerIO);
      self.postMessage({ id, ok: true, result });
    } catch (err) {
      self.postMessage({
        id, ok: false,
        error: { name: err?.name ?? 'Error', message: err?.message ?? String(err) },
      });
    }
  });
}

export default TinycWorker;
