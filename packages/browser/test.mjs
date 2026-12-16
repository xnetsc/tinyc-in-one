// Glue-logic tests for tinyc-web, run in Node against a mock
// native module that implements the libtcc export names, supplied
// through the internal loadTinycWithNative test seam.
// Run: npm test   (node --test test.mjs)

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readdirSync, readFileSync, statSync } from 'node:fs';
import { createHash } from 'node:crypto';
import http from 'node:http';

import {
  loadTinyc,
  loadTinycWithNative,
  VirtualFS,
  TinycProcess,
  TCC_OUTPUT,
  TinycMissingExportError,
  TinycRunNotSupportedError,
  VIRTUAL_BIN_PATH,
  sysrootManifest,
  DEFAULT_TARGET,
  DEFAULT_RUN_OUTPUT,
  SUPPORTED_TARGETS,
  isRunnableTarget,
  targetModuleFiles,
  loadSysrootManifest,
  getLoadedTargets,
  clearTargetModuleCache,
  runWasmModule,
  runWasmModuleSync,
  WasiExit,
  TinycMissingImportError,
  registerGlobalShim,
  registerGlobalShims,
  unregisterGlobalShim,
  createDefaultIO,
  writeModuleData,
  readModuleData,
  readModuleCString,
  parseManifestEnvelopes,
  withFileResolution,
  isFileOpenImport,
  runStandaloneProduct,
  FILE_LAYER_ENV_NAMES,
  FILE_LAYER_WASI_NAMES,
} from './index.mjs';
import { createFileShims } from './runtime-shims-files.mjs';
import { createWasiFileLayer } from './wasi-fd-layer.mjs';
import { WASI_ERRNO } from './runtime-core.mjs';
import { TinycWorker } from './worker.mjs';
import { IndexedDbFsStore, MemoryFsStore } from './vfs-store.mjs';

/** The asset envelope file's text form, exactly as
 *  build-asset-envelopes.mjs writes it. */
function envelopeText(key, payload) {
  return (
    'globalThis.__TINYC_ASSET_REGISTRY__ ??= Object.create(null);\n' +
    `globalThis.__TINYC_ASSET_REGISTRY__[${JSON.stringify(key)}] = ` +
    `${JSON.stringify(payload)};\n`
  );
}

/** A fetch stub serving one sysroot envelope whose every manifest
 *  entry carries the bytes 'asset-bytes'. Records requested URLs
 *  in `fetched` when given. */
async function sysrootEnvelopeFetch(target, fetched) {
  const manifest = await loadSysrootManifest(target);
  const b64 = Buffer.from('asset-bytes').toString('base64');
  const files = {};
  for (const e of [...(manifest.includeFiles ?? []), ...(manifest.libFiles ?? [])]) {
    files[e.source] = b64;
  }
  return async (url) => {
    if (fetched) fetched.push(String(url));
    return {
      ok: true,
      status: 200,
      text: async () => envelopeText(`sysroot-${target}`, { files }),
    };
  };
}

// ---------------------------------------------------------------------
// Mock native module: same export names as libtcc.h, JS values pass
// through as-is (mock mode in the bridge). Records every call.
// ---------------------------------------------------------------------
function makeMock(overrides = {}) {
  const calls = [];
  const mock = {
    calls,
    errorFunc: null,
    main(argc, argv) { calls.push(['main', argc, argv]); return 3; },
    tinyc_main(argc, argv) { calls.push(['tinyc_main', argc, argv]); return 7; },
    tcc_new() { calls.push(['tcc_new']); return { fakeState: true }; },
    tcc_delete(h) { calls.push(['tcc_delete', h]); },
    tcc_set_lib_path(h, p) { calls.push(['tcc_set_lib_path', h, p]); },
    tcc_set_error_func(h, opaque, fn) {
      calls.push(['tcc_set_error_func', h]);
      mock.errorFunc = fn;
    },
    tcc_set_options(h, s) { calls.push(['tcc_set_options', h, s]); return 0; },
    tcc_add_include_path(h, p) { calls.push(['tcc_add_include_path', h, p]); return 0; },
    tcc_add_sysinclude_path(h, p) { calls.push(['tcc_add_sysinclude_path', h, p]); return 0; },
    tcc_define_symbol(h, s, v) { calls.push(['tcc_define_symbol', h, s, v]); },
    tcc_undefine_symbol(h, s) { calls.push(['tcc_undefine_symbol', h, s]); },
    tcc_add_file(h, f) { calls.push(['tcc_add_file', h, f]); return 0; },
    tcc_compile_string(h, src) { calls.push(['tcc_compile_string', h, src]); return 0; },
    tcc_set_output_type(h, t) { calls.push(['tcc_set_output_type', h, t]); return 0; },
    tcc_add_library_path(h, p) { calls.push(['tcc_add_library_path', h, p]); return 0; },
    tcc_add_library(h, l) { calls.push(['tcc_add_library', h, l]); return 0; },
    tcc_output_file(h, f) { calls.push(['tcc_output_file', h, f]); return 0; },
    tcc_relocate(h) { calls.push(['tcc_relocate', h]); return 0; },
    tcc_get_symbol(h, n) { calls.push(['tcc_get_symbol', h, n]); return 0; },
  };
  return Object.assign(mock, overrides);
}

const callsNamed = (mock, name) => mock.calls.filter((c) => c[0] === name);

// ---------------------------------------------------------------------
// Virtual FS: three intake sources
// ---------------------------------------------------------------------

test('vfs: string and bytes sources round-trip', async () => {
  const fs = new VirtualFS();
  await fs.addFile('/src/main.c', 'int main() { return 0; }');
  fs.addFileSync('src/util.c', new TextEncoder().encode('int util;'));
  assert.equal(fs.readTextFile('/src/main.c'), 'int main() { return 0; }');
  assert.equal(fs.readTextFile('/src/util.c'), 'int util;');
  assert.ok(fs.hasFile('/src/main.c'));
  assert.deepEqual(fs.listFiles('/src'), ['/src/main.c', '/src/util.c']);
});

test('vfs: addFile stages string/bytes content synchronously', async () => {
  const fs = new VirtualFS();
  const native = new Map();
  fs.mountTo({
    mkdirTree() {},
    writeFile(p, bytes) { native.set(p, bytes); },
    unlink(p) { if (!native.delete(p)) throw new Error('missing'); },
  });
  // No await before these assertions: for content whose bytes are
  // at hand, the file is staged — index, content cache and the
  // native mirror — in the same turn, so a synchronous compile or
  // read issued right after the call (the way the browser consumer
  // test drives the package) already sees it. Only the store write
  // is still in flight; the returned promise settles it.
  const pending = fs.addFile('/src/sync.c', 'int sync_stage;');
  assert.ok(fs.hasFile('/src/sync.c'));
  assert.equal(fs.readTextFile('/src/sync.c'), 'int sync_stage;');
  assert.ok(native.has('/src/sync.c'));
  await pending;
  const pendingBytes = fs.addFile('/src/sync2.c', new Uint8Array([65]));
  assert.ok(fs.hasFile('/src/sync2.c'));
  assert.ok(native.has('/src/sync2.c'));
  await pendingBytes;
});

test('vfs: removeFile deletes the map entry and the mounted native mirror', async () => {
  const fs = new VirtualFS();
  const native = new Map();
  fs.mountTo({
    mkdirTree() {},
    writeFile(p, bytes) { native.set(p, bytes); },
    unlink(p) { if (!native.delete(p)) throw new Error('missing'); },
  });
  await fs.addFile('/out/prog.wasm', new Uint8Array([1, 2, 3]));
  assert.ok(native.has('/out/prog.wasm')); // write was mirrored
  assert.equal(fs.removeFile('/out/prog.wasm'), true);
  assert.equal(fs.hasFile('/out/prog.wasm'), false);
  assert.equal(native.has('/out/prog.wasm'), false); // mirror unlinked too
  assert.equal(fs.removeFile('/out/prog.wasm'), false); // already gone
  // A file that only exists natively is still unlinked by path.
  native.set('/out/native-only.o', new Uint8Array([9]));
  assert.equal(fs.removeFile('/out/native-only.o'), true);
  assert.equal(native.has('/out/native-only.o'), false);
});

test('vfs: clear removes everything except the sysroot', async () => {
  const fs = new VirtualFS();
  fs.addFileSync('/sysroot/include/stdio.h', '#pragma once');
  fs.addFileSync('/src/main.c', 'int main() {}');
  fs.addFileSync('/out/main.wasm', new Uint8Array([0]));
  assert.equal(fs.clear(), 2);
  assert.deepEqual(fs.listFiles(), ['/sysroot/include/stdio.h']);
});

test('vfs: Tinyc instance shortcuts cover write/read/list/remove/clear', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  await tinyc.addFile('/src/a.c', 'int a;');
  tinyc.addFileSync('/out/a.wasm', new Uint8Array([7]));
  assert.equal(tinyc.readTextFile('/src/a.c'), 'int a;');
  assert.deepEqual(tinyc.readFile('/out/a.wasm'), new Uint8Array([7]));
  assert.deepEqual(tinyc.listFiles('/out'), ['/out/a.wasm']);
  assert.equal(tinyc.removeFile('/out/a.wasm'), true);
  assert.equal(tinyc.hasFile('/out/a.wasm'), false);
  assert.equal(tinyc.clearFiles(), 1);
  assert.deepEqual(tinyc.listFiles(), []);
});

test('vfs: File and Blob sources', async () => {
  const fs = new VirtualFS();
  const file = new File(['#define FROM_FILE 1\n'], 'defs.h', { type: 'text/plain' });
  const blob = new Blob(['#define FROM_BLOB 2\n']);
  await fs.addFile('/inc/defs.h', file);
  await fs.addFile('/inc/blob.h', blob);
  assert.equal(fs.readTextFile('/inc/defs.h'), '#define FROM_FILE 1\n');
  assert.equal(fs.readTextFile('/inc/blob.h'), '#define FROM_BLOB 2\n');
});

test('vfs: URL source via injected fetch', async () => {
  const fs = new VirtualFS();
  const body = '#define FROM_URL 3\n';
  const fetchImpl = async (url) => {
    assert.equal(url, 'https://example.com/net.h');
    return {
      ok: true,
      status: 200,
      arrayBuffer: async () => new TextEncoder().encode(body).buffer,
    };
  };
  await fs.addFileFromUrl('/net/net.h', 'https://example.com/net.h', { fetchImpl });
  assert.equal(fs.readTextFile('/net/net.h'), body);
});

test('vfs: URL source reports HTTP failure', async () => {
  const fs = new VirtualFS();
  const fetchImpl = async () => ({ ok: false, status: 404, arrayBuffer: async () => new ArrayBuffer(0) });
  await assert.rejects(
    fs.addFileFromUrl('/x.h', 'https://example.com/x.h', { fetchImpl }),
    /404/
  );
});

// ---------------------------------------------------------------------
// URL add surfaces on a state: the include closure is prefetched
// from registered URL directories before compilation. A fetch
// attempt is recorded per (destination directory, URL) pair, so a
// name fetched beside one file never suppresses the same URL
// fetched into another directory, and a miss in one directory is
// not probed again for that directory.
// ---------------------------------------------------------------------

/** A fetch stub serving a fixed URL -> text map; URLs outside the
 *  map answer 404. Every requested URL is recorded in `fetched`. */
function urlMapFetch(map, fetched) {
  return async (url) => {
    const u = String(url);
    fetched.push(u);
    if (!(u in map)) {
      return { ok: false, status: 404, arrayBuffer: async () => new ArrayBuffer(0) };
    }
    const bytes = new TextEncoder().encode(map[u]);
    return {
      ok: true,
      status: 200,
      arrayBuffer: async () => bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength),
    };
  };
}

test('url: a header fetched beside an added file still resolves through an include directory', async () => {
  const fetched = [];
  const fetchImpl = urlMapFetch({
    'https://example.test/src/remote.c':
      '#include "remote.h"\nint remote(void) { return REMOTE_VALUE; }\n',
    'https://example.test/src/remote.h':
      '#ifndef REMOTE_H\n#define REMOTE_H\n#define REMOTE_VALUE 42\n#endif\n',
  }, fetched);
  const tinyc = await loadTinycWithNative(makeMock());
  const state = tinyc.createState();
  // Fetch the source first: its quoted include lands beside it, in
  // the added file's own /url directory.
  await state.addFileFromUrl('https://example.test/src/remote.c', { fetchImpl });
  // The same header must still be fetched into the include
  // directory's mirror when the main source is compiled: the
  // earlier fetch went to a different destination directory.
  const mirror = await state.addIncludePathFromUrl('https://example.test/src', { fetchImpl });
  const main = '#include "remote.h"\nint main(void) { return REMOTE_VALUE; }\n';
  await state.compileStringAsync(main, { fetchImpl });
  assert.equal(tinyc.hasFile(`${mirror}/remote.h`), true);
  assert.equal(tinyc.readTextFile(`${mirror}/remote.h`).includes('REMOTE_VALUE 42'), true);
  const headerFetches = () => fetched.filter((u) => u.endsWith('/remote.h')).length;
  assert.equal(headerFetches(), 2); // one per destination directory
  // Compiling again fetches nothing more: the header is present in
  // the mirror, and the attempt is on record for that directory.
  await state.compileStringAsync(main, { fetchImpl });
  assert.equal(headerFetches(), 2);
  state.delete();
});

test('url: a missing header is probed once per directory, not once per compile', async () => {
  const fetched = [];
  const fetchImpl = urlMapFetch({}, fetched);
  const tinyc = await loadTinycWithNative(makeMock());
  const state = tinyc.createState();
  await state.addIncludePathFromUrl('https://example.test/inc', { fetchImpl });
  const main = '#include "nope.h"\nint main(void) { return 0; }\n';
  await state.compileStringAsync(main, { fetchImpl });
  await state.compileStringAsync(main, { fetchImpl });
  assert.deepEqual(fetched, ['https://example.test/inc/nope.h']);
  state.delete();
});

// ---------------------------------------------------------------------
// File resolution (the one rule): on every asynchronous compiler
// entry point, a file the virtual FS does not hold is resolved
// local -> session memory -> network, with the base directory
// standing in for the virtual FS root — plain paths included, no
// URL registration needed. A retrieved file is written back, so
// a second resolution fetches nothing; a failed write-back
// leaves the file in the session memory cache and never fails
// the resolution.
// ---------------------------------------------------------------------

/** A store whose writes always fail: staged content stays in
 *  the filesystem's session view, nothing ever persists. */
function makeFailingFsStore() {
  const store = {
    kind: 'fake',
    index: new Map(),
    async open() { return store.index; },
    async get() { return null; },
    async put() { throw new Error('store unavailable'); },
    async delete() {},
    async close() {},
  };
  return store;
}

test('resolution: a missing root source is fetched against the base directory and cached', async () => {
  const fetched = [];
  const fetchImpl = urlMapFetch({
    'https://example.test/app/src/main.c': 'int main(void) { return 0; }\n',
  }, fetched);
  const tinyc = await loadTinycWithNative(makeMock());
  const state = tinyc.createState();
  await state.compileFileAsync('/src/main.c',
    { fetchImpl, baseUrl: 'https://example.test/app/' });
  assert.equal(tinyc.readTextFile('/src/main.c'), 'int main(void) { return 0; }\n');
  assert.deepEqual(fetched, ['https://example.test/app/src/main.c']);
  // Written back: the second compile reads it locally.
  await state.compileFileAsync('/src/main.c',
    { fetchImpl, baseUrl: 'https://example.test/app/' });
  assert.deepEqual(fetched, ['https://example.test/app/src/main.c']);
  state.delete();
});

test('resolution: a header missing from a plain include directory is fetched by its candidate path, transitively', async () => {
  const fetched = [];
  const fetchImpl = urlMapFetch({
    'https://example.test/app/inc/defs.h':
      '#include "more.h"\n#define FROM_DEFS 1\n',
    'https://example.test/app/inc/more.h': '#define FROM_MORE 2\n',
  }, fetched);
  const tinyc = await loadTinycWithNative(makeMock());
  const state = tinyc.createState();
  state.addIncludePath('/inc');
  const main = '#include <defs.h>\nint main(void) { return FROM_DEFS + FROM_MORE; }\n';
  await state.compileStringAsync(main,
    { fetchImpl, baseUrl: 'https://example.test/app' });
  assert.equal(tinyc.readTextFile('/inc/defs.h').includes('FROM_DEFS'), true);
  assert.equal(tinyc.readTextFile('/inc/more.h').includes('FROM_MORE'), true);
  assert.deepEqual([...fetched].sort(), [
    'https://example.test/app/inc/defs.h',
    'https://example.test/app/inc/more.h',
  ]);
  await state.compileStringAsync(main,
    { fetchImpl, baseUrl: 'https://example.test/app' });
  assert.equal(fetched.length, 2);
  state.delete();
});

test('resolution: a library missing from a plain -L directory is fetched by its candidate path', async () => {
  const fetched = [];
  const fetchImpl = urlMapFetch({
    'https://example.test/app/libs/libfoo.a': 'archive-bytes',
  }, fetched);
  const tinyc = await loadTinycWithNative(makeMock());
  const state = tinyc.createState();
  state.addLibraryPath('/libs');
  await state.addLibraryAsync('foo',
    { fetchImpl, baseUrl: 'https://example.test/app/' });
  assert.equal(tinyc.hasFile('/libs/libfoo.a'), true);
  assert.ok(fetched.includes('https://example.test/app/libs/libfoo.a'));
  const afterFirst = fetched.length;
  // Present locally now: the native lookup is left untouched and
  // nothing is fetched again.
  await state.addLibraryAsync('foo',
    { fetchImpl, baseUrl: 'https://example.test/app/' });
  assert.equal(fetched.length, afterFirst);
  state.delete();
});

test('resolution: a failed write-back leaves the file in the memory cache; the fetch still succeeds', async () => {
  const fetched = [];
  const fetchImpl = urlMapFetch({
    'https://example.test/app/src/main.c': 'int main(void) { return 0; }\n',
  }, fetched);
  const tinyc = await loadTinycWithNative(makeMock(),
    { fsStore: makeFailingFsStore() });
  const state = tinyc.createState();
  await state.compileFileAsync('/src/main.c',
    { fetchImpl, baseUrl: 'https://example.test/app/' });
  assert.deepEqual(fetched, ['https://example.test/app/src/main.c']);
  // The file is cleared from the FS view; the second resolution
  // still fetches nothing — the memory cache serves it (and
  // retries the write-back, which fails again and keeps it).
  tinyc.clearFiles();
  assert.equal(tinyc.hasFile('/src/main.c'), false);
  await state.compileFileAsync('/src/main.c',
    { fetchImpl, baseUrl: 'https://example.test/app/' });
  assert.deepEqual(fetched, ['https://example.test/app/src/main.c']);
  state.delete();
});

test('resolution: a file present locally is never fetched', async () => {
  const fetched = [];
  const fetchImpl = urlMapFetch({}, fetched);
  const tinyc = await loadTinycWithNative(makeMock());
  await tinyc.addFile('/src/main.c', 'int local;\n');
  const state = tinyc.createState();
  await state.compileFileAsync('/src/main.c',
    { fetchImpl, baseUrl: 'https://example.test/app/' });
  assert.deepEqual(fetched, []);
  state.delete();
});

test('resolution: a file missing everywhere stays missing, probed once per state', async () => {
  const fetched = [];
  const fetchImpl = urlMapFetch({}, fetched);
  const tinyc = await loadTinycWithNative(makeMock());
  const state = tinyc.createState();
  await assert.rejects(
    state.compileFileAsync('/src/nope.c',
      { fetchImpl, baseUrl: 'https://example.test/app/' }),
    /no such file/);
  await assert.rejects(
    state.compileFileAsync('/src/nope.c',
      { fetchImpl, baseUrl: 'https://example.test/app/' }),
    /no such file/);
  assert.deepEqual(fetched, ['https://example.test/app/src/nope.c']);
  state.delete();
});

test('resolution: callMainAsync retrieves a plain missing source argument', async () => {
  const fetched = [];
  const fetchImpl = urlMapFetch({
    'https://example.test/app/src/main.c': 'int main(void) { return 0; }\n',
  }, fetched);
  const tinyc = await loadTinycWithNative(makeMock());
  const rc = await tinyc.callMainAsync(['/src/main.c'],
    { fetchImpl, baseUrl: 'https://example.test/app/' });
  assert.equal(typeof rc, 'number');
  assert.deepEqual(fetched, ['https://example.test/app/src/main.c']);
  assert.equal(tinyc.hasFile('/src/main.c'), true);
});

test('resolution: sysroot extraction survives a failing store write', async () => {
  const target = 'x86_64-windows';
  const manifest = {
    includeFiles: [{ path: '/sysroot/include/x.h', source: 'x.h' }],
    libFiles: [],
    includeDir: '/sysroot/include',
  };
  const files = { 'x.h': Buffer.from('asset-bytes').toString('base64') };
  const fetchImpl = async (url) => {
    if (String(url).endsWith('.stamp.tinyc.js')) {
      return { ok: false, status: 404, text: async () => 'not found' };
    }
    return {
      ok: true,
      status: 200,
      text: async () => envelopeText(`sysroot-${target}`, { files }),
    };
  };
  delete globalThis.__TINYC_ASSET_REGISTRY__;
  // The load itself is the assertion: with a store whose every
  // write fails, extraction used to reject out of loadTinyc.
  const tinyc = await loadTinycWithNative(makeMock(), {
    target,
    fsStore: makeFailingFsStore(),
    sysroot: { manifest, baseUrl: 'https://example.test/sys/', fetchImpl },
  });
  // The envelope was retrieved and the entry staged in the
  // session view, even though no store write ever landed.
  assert.ok(tinyc.fs.hasFile('/sysroot/include/x.h'));
  assert.equal(
    await tinyc.readTextFileAsync('/sysroot/include/x.h'), 'asset-bytes');
  delete globalThis.__TINYC_ASSET_REGISTRY__;
});

// ---------------------------------------------------------------------
// Virtual FS: a store write that fails after staging (round 274)
//
// A store with an IndexedDB-shaped per-record size limit: puts
// over the limit reject with the browser's own message shape,
// smaller puts land. Staging a service pair the way
// loadServiceImage stages it (best-effort addFile per entry) then
// leaves the oversized entry in the session index with no store
// record and — once the second entry's staging evicts it from
// the 16 MB content cache — no cached bytes either. The two
// faces of the FS must agree about that state, and the failure
// must be answered by name, never by a silent "no such file".
// ---------------------------------------------------------------------
function makeSizeLimitedFsStore(limit) {
  const records = new Map();
  const store = {
    kind: 'fake',
    index: new Map(),
    async open() { return store.index; },
    async get(path) {
      const r = records.get(path);
      return r ? { bytes: r.bytes, size: r.size, mtime: r.mtime } : null;
    },
    async put(path, record) {
      if (record.bytes.byteLength > limit) {
        throw new Error(
          'The serialized keys and/or value are too large ' +
          `(size=${record.bytes.byteLength} bytes, max=${limit} bytes)`);
      }
      records.set(path, {
        bytes: record.bytes, size: record.size, mtime: record.mtime,
      });
    },
    async delete(path) { records.delete(path); },
    async close() {},
  };
  return store;
}

const SVCIMG_PATH = '/sysroot/lib/x86_64-none/service-x86_64-peer-none.img';
const PEERPLAN_PATH = '/sysroot/lib/x86_64-none/peerplan-x86_64.bin';

/** Stage the pair the way loadServiceImage does: best-effort
 *  addFile per entry, the rejection swallowed. The image is
 *  17 MB — over the store limit below and over the content
 *  cache cap, so staging the plan after it evicts its bytes
 *  from the cache. */
async function stageServicePair(fs) {
  const image = new Uint8Array(17 * 1024 * 1024).fill(7);
  try { await fs.addFile(SVCIMG_PATH, image); } catch { /* best-effort */ }
  try { await fs.addFile(PEERPLAN_PATH, new Uint8Array(176)); } catch { /* best-effort */ }
  return image;
}

test('vfs store: a failed write-back is recorded and named by the read paths', async () => {
  const store = makeSizeLimitedFsStore(8 * 1024 * 1024);
  await store.open();
  const fs = new VirtualFS(store);
  await stageServicePair(fs);
  // The image is staged (hasFile) but never persisted; the plan
  // persisted normally and carries no recorded failure.
  assert.equal(fs.hasFile(SVCIMG_PATH), true);
  assert.match(fs.persistenceError(SVCIMG_PATH).message, /too large/);
  assert.equal(fs.persistenceError(PEERPLAN_PATH), null);
  assert.deepEqual(await fs.readFileAsync(PEERPLAN_PATH), new Uint8Array(176));
  // The async read names the real state and the store failure —
  // not the not-present error hasFile would contradict.
  await assert.rejects(fs.readFileAsync(SVCIMG_PATH), (err) => {
    assert.match(err.message, /staged for this session only/);
    assert.match(err.message, /too large/);
    assert.doesNotMatch(err.message, /no such file/);
    return true;
  });
  // The synchronous read names the same state instead of
  // claiming the file is persisted.
  assert.throws(() => fs.readFile(SVCIMG_PATH), /staged for this session only/);
  // Removal clears the recorded failure with the file.
  assert.equal(fs.removeFile(SVCIMG_PATH), true);
  assert.equal(fs.hasFile(SVCIMG_PATH), false);
  assert.equal(fs.persistenceError(SVCIMG_PATH), null);
});

test('vfs store: a session-only file is read back from the module FS mirror', async () => {
  const store = makeSizeLimitedFsStore(8 * 1024 * 1024);
  await store.open();
  const fs = new VirtualFS(store);
  const native = new Map();
  const notPresent = () => {
    const e = new Error('missing');
    e.name = 'ErrnoError';
    e.errno = 44;
    return e;
  };
  await fs.mountTo({
    mkdirTree() {},
    writeFile(p, bytes) { native.set(p, bytes); },
    unlink(p) { if (!native.delete(p)) throw notPresent(); },
    stat(p) { if (!native.has(p)) throw notPresent(); return {}; },
    readFile(p) {
      const b = native.get(p);
      if (!b) throw notPresent();
      return b;
    },
  });
  const image = await stageServicePair(fs);
  assert.match(fs.persistenceError(SVCIMG_PATH).message, /too large/);
  // The store holds no record and the cache no longer holds the
  // bytes, but the mirror _stage wrote them into does: the read
  // serves the exact staged content.
  assert.deepEqual(await fs.readFileAsync(SVCIMG_PATH), image);
});

test('vfs store: a landed write clears an earlier recorded failure', async () => {
  const backing = new Map();
  const store = makeFakeFsStore(backing);
  await store.open();
  const fs = new VirtualFS(store);
  // Fail exactly one put, then let writes land again.
  const realPut = store.put.bind(store);
  let failOnce = true;
  store.put = async (path, record) => {
    if (failOnce) {
      failOnce = false;
      throw new Error('store unavailable');
    }
    return realPut(path, record);
  };
  // The awaited path: the rejection propagates and is recorded.
  await assert.rejects(fs.addFile('/src/flaky.c', 'int flaky;'), /store unavailable/);
  assert.match(fs.persistenceError('/src/flaky.c').message, /store unavailable/);
  // A later write of the same path lands and clears the record.
  await fs.addFile('/src/flaky.c', 'int flaky;');
  assert.equal(fs.persistenceError('/src/flaky.c'), null);
  // The queued (synchronous) path records and clears the same
  // way, and whenIdle keeps rethrowing the queued failure.
  failOnce = true;
  fs.addFileSync('/src/flaky2.c', 'int flaky2;');
  await assert.rejects(fs.whenIdle(), /store unavailable/);
  assert.match(fs.persistenceError('/src/flaky2.c').message, /store unavailable/);
  fs.addFileSync('/src/flaky2.c', 'int flaky2;');
  await fs.whenIdle();
  assert.equal(fs.persistenceError('/src/flaky2.c'), null);
});

// ---------------------------------------------------------------------
// Virtual FS: persistent store (vfs-store.mjs)
//
// Fake store with IndexedDB semantics, no third-party fake: records
// live in a backing Map shared by every store instance over it (the
// "database"), open() rebuilds the index from the records, and puts
// and deletes land asynchronously through a timer queue — so a
// synchronous write is only durable once the queue has been awaited
// (fs/instance whenIdle()).
// ---------------------------------------------------------------------
function makeFakeFsStore(backing = new Map(), { delayMs = 1 } = {}) {
  const store = {
    kind: 'fake',
    index: new Map(),
    async open() {
      store.index = new Map();
      for (const [p, r] of backing) {
        store.index.set(p, { size: r.size, mtime: r.mtime });
      }
      return store.index;
    },
    async get(path) {
      const r = backing.get(path);
      return r ? { bytes: r.bytes, size: r.size, mtime: r.mtime } : null;
    },
    put(path, record) {
      return new Promise((resolve) => setTimeout(() => {
        backing.set(path, { bytes: record.bytes, size: record.size, mtime: record.mtime });
        resolve();
      }, delayMs));
    },
    delete(path) {
      return new Promise((resolve) => setTimeout(() => {
        backing.delete(path);
        resolve();
      }, delayMs));
    },
    async close() {},
  };
  return store;
}

test('vfs store: files persist across instances of the same target', async () => {
  const backing = new Map();
  const first = await loadTinycWithNative(makeMock(), { fsStore: makeFakeFsStore(backing) });
  await first.addFile('/src/keep.c', 'int keep;');
  first.addFileSync('/src/sync.c', 'int sync;');
  // The synchronous write is staged in memory immediately but only
  // queued for the store: the backing record is not there yet.
  assert.equal(backing.has('/src/sync.c'), false);
  await first.whenIdle();
  assert.equal(backing.has('/src/sync.c'), true);

  const second = await loadTinycWithNative(makeMock(), { fsStore: makeFakeFsStore(backing) });
  assert.deepEqual(second.listFiles('/src'), ['/src/keep.c', '/src/sync.c']);
  assert.equal(await second.readTextFileAsync('/src/keep.c'), 'int keep;');
  assert.equal(await second.readTextFileAsync('/src/sync.c'), 'int sync;');
  assert.deepEqual(
    await second.exportFileAsync('/src/keep.c'),
    new TextEncoder().encode('int keep;')
  );
});

test('vfs store: removeFile and clear stay deleted across instances', async () => {
  const backing = new Map();
  const first = await loadTinycWithNative(makeMock(), { fsStore: makeFakeFsStore(backing) });
  await first.addFile('/src/gone.c', 'x');
  await first.addFile('/src/cleared.c', 'y');
  await first.addFile('/sysroot/include/kept.h', 'z');
  assert.equal(first.removeFile('/src/gone.c'), true);
  assert.equal(first.clearFiles(), 1); // only /src/cleared.c; sysroot is kept
  await first.whenIdle();

  const second = await loadTinycWithNative(makeMock(), { fsStore: makeFakeFsStore(backing) });
  assert.deepEqual(second.listFiles(), ['/sysroot/include/kept.h']);
  assert.equal(second.hasFile('/src/gone.c'), false);
  assert.equal(second.hasFile('/src/cleared.c'), false);
});

test('vfs store: a second load of the same target sysroot fetches nothing', async () => {
  const backing = new Map();
  let fetches = 0;
  const serve = await sysrootEnvelopeFetch('x86_64-windows');
  const fetchImpl = async (url) => {
    fetches += 1;
    return serve(url);
  };
  const opts = () => ({
    target: 'x86_64-windows',
    fsStore: makeFakeFsStore(backing),
    sysroot: { fetchImpl, includeBinaries: true },
  });
  const first = await loadTinycWithNative(makeMock(), opts());
  assert.ok(fetches > 0);
  assert.ok(first.fs.hasFile('/sysroot/include/stddef.h'));
  const afterFirst = fetches;

  const second = await loadTinycWithNative(makeMock(), opts());
  assert.equal(fetches, afterFirst); // every entry was a store hit
  assert.ok(second.fs.hasFile('/sysroot/include/stddef.h'));
  assert.ok(second.fs.hasFile('/sysroot/lib/libtcc1.a'));
  delete globalThis.__TINYC_ASSET_REGISTRY__;
});

/** A fetch stub serving one target's sysroot stamp file and
 *  envelope: `files` maps manifest sources to their text bytes,
 *  and both payloads carry the content hash the envelope
 *  generator computes for exactly those bytes (the canonical
 *  form of build-asset-envelopes.mjs's sysrootContentHash).
 *  Records requested URLs in `fetched` when given. */
function stampedSysrootFetch(target, files, fetched) {
  const b64 = {};
  for (const [source, text] of Object.entries(files)) {
    b64[source] = Buffer.from(text).toString('base64');
  }
  const hash = createHash('sha256');
  for (const source of Object.keys(b64).sort()) {
    hash.update(source);
    hash.update('\0');
    hash.update(b64[source]);
    hash.update('\0');
  }
  const contentHash = hash.digest('hex');
  return async (url) => {
    const u = String(url);
    if (fetched) fetched.push(u);
    if (u.endsWith(`sysroot-${target}.stamp.tinyc.js`)) {
      return {
        ok: true, status: 200,
        text: async () => envelopeText(`sysroot-${target}-stamp`, { contentHash }),
      };
    }
    return {
      ok: true, status: 200,
      text: async () => envelopeText(`sysroot-${target}`, { files: b64, contentHash }),
    };
  };
}

test('vfs store: a sysroot staged by an older build is re-extracted when the served content hash changes', async () => {
  const target = 'wasm32-wasi';
  const realManifest = await loadSysrootManifest(target);
  // The old build's manifest: the current one plus a library
  // that shipped as a dylink unit then and as a static archive
  // now — the form change whose stale unit kept resolving after
  // the upgrade, because nothing ever removed it from the store.
  const oldManifest = {
    ...realManifest,
    libFiles: [
      ...realManifest.libFiles,
      {
        binary: true,
        path: '/sysroot/lib/libpqc.tinyc.js',
        source: 'lib/wasm32-wasi/libpqc.tinyc.js',
      },
    ],
  };
  const filesFor = (manifest, text) => {
    const files = {};
    for (const e of [...(manifest.includeFiles ?? []), ...(manifest.libFiles ?? [])]) {
      files[e.source] = text;
    }
    return files;
  };
  const backing = new Map();

  // Phase 1: the old build stages its sysroot into the store,
  // and the user keeps a file of their own beside it.
  delete globalThis.__TINYC_ASSET_REGISTRY__;
  const first = await loadTinycWithNative(makeMock(), {
    target,
    fsStore: makeFakeFsStore(backing),
    sysroot: {
      manifest: oldManifest,
      fetchImpl: stampedSysrootFetch(target, filesFor(oldManifest, 'old-bytes')),
      includeBinaries: true,
    },
  });
  assert.ok(first.fs.hasFile('/sysroot/lib/libpqc.tinyc.js'));
  assert.equal(await first.readTextFileAsync('/sysroot/include/stdio.h'), 'old-bytes');
  await first.addFile('/src/mine.c', 'int mine;');
  await first.whenIdle();

  // Phase 2: the new build — a fresh page, so the asset
  // registry is empty — loads against the same store. Its
  // manifest no longer lists the unit, its bytes differ, and
  // the stamp it serves differs from the recorded one.
  delete globalThis.__TINYC_ASSET_REGISTRY__;
  const fetched2 = [];
  const second = await loadTinycWithNative(makeMock(), {
    target,
    fsStore: makeFakeFsStore(backing),
    sysroot: {
      fetchImpl: stampedSysrootFetch(target, filesFor(realManifest, 'new-bytes'), fetched2),
      includeBinaries: true,
    },
  });
  // The stale unit is gone from the FS and from the store, so
  // library resolution over the sysroot directory can no longer
  // find it; the static archive that replaced it is staged,
  // with the new build's bytes, and so is a header both builds
  // list (same path, changed content: refreshed, not kept).
  assert.equal(second.fs.hasFile('/sysroot/lib/libpqc.tinyc.js'), false);
  assert.equal(backing.has('/sysroot/lib/libpqc.tinyc.js'), false);
  assert.ok(second.fs.hasFile('/sysroot/lib/libpqc.a'));
  assert.equal(await second.readTextFileAsync('/sysroot/lib/libpqc.a'), 'new-bytes');
  assert.equal(await second.readTextFileAsync('/sysroot/include/stdio.h'), 'new-bytes');
  // The user's own file, outside the sysroot scope, is intact.
  assert.equal(await second.readTextFileAsync('/src/mine.c'), 'int mine;');
  assert.ok(fetched2.some((u) => u.endsWith('sysroot-wasm32-wasi.tinyc.js')));

  // Phase 3: the same build again — the recorded stamp matches
  // the served one, so the envelope is not retrieved again;
  // only the stamp file is.
  delete globalThis.__TINYC_ASSET_REGISTRY__;
  const fetched3 = [];
  const third = await loadTinycWithNative(makeMock(), {
    target,
    fsStore: makeFakeFsStore(backing),
    sysroot: {
      fetchImpl: stampedSysrootFetch(target, filesFor(realManifest, 'new-bytes'), fetched3),
      includeBinaries: true,
    },
  });
  assert.ok(third.fs.hasFile('/sysroot/lib/libpqc.a'));
  assert.equal(
    fetched3.filter((u) => u.endsWith('sysroot-wasm32-wasi.tinyc.js')).length, 0);
  assert.ok(
    fetched3.some((u) => u.endsWith('sysroot-wasm32-wasi.stamp.tinyc.js')));
  delete globalThis.__TINYC_ASSET_REGISTRY__;
});

test('vfs store: a deployment serving no sysroot stamp keeps the per-entry behavior', async () => {
  const target = 'x86_64-windows';
  const backing = new Map();
  // Seed the store the way a pre-stamp build left it: a sysroot
  // file the current manifest does not list, and no stamp.
  const seed = await loadTinycWithNative(makeMock(), {
    fsStore: makeFakeFsStore(backing),
  });
  await seed.addFile('/sysroot/lib/libpqc.tinyc.js', 'stale-unit');
  await seed.whenIdle();

  const serve = await sysrootEnvelopeFetch(target);
  const fetchImpl = async (url) => {
    if (String(url).endsWith('.stamp.tinyc.js')) {
      return { ok: false, status: 404, text: async () => 'not found' };
    }
    return serve(url);
  };
  delete globalThis.__TINYC_ASSET_REGISTRY__;
  const tinyc = await loadTinycWithNative(makeMock(), {
    target,
    fsStore: makeFakeFsStore(backing),
    sysroot: { fetchImpl, includeBinaries: true },
  });
  // Nothing was dropped: with no stamp served there is no basis
  // to distrust the persisted sysroot, and the manifest's
  // entries staged as usual.
  assert.ok(tinyc.fs.hasFile('/sysroot/lib/libpqc.tinyc.js'));
  assert.ok(tinyc.fs.hasFile('/sysroot/include/stddef.h'));
  delete globalThis.__TINYC_ASSET_REGISTRY__;
});

test('vfs store: sync read of a restored-but-uncached file names the async read', async () => {
  const backing = new Map();
  const first = await loadTinycWithNative(makeMock(), { fsStore: makeFakeFsStore(backing) });
  await first.addFile('/src/cold.c', 'int cold;');

  const second = await loadTinycWithNative(makeMock(), { fsStore: makeFakeFsStore(backing) });
  assert.throws(() => second.readFile('/src/cold.c'), /readFileAsync/);
  assert.throws(() => second.exportFile('/src/cold.c'), /exportFileAsync/);
  assert.equal(await second.readTextFileAsync('/src/cold.c'), 'int cold;');
  // The async read warmed the cache: the sync read now succeeds.
  assert.equal(second.readTextFile('/src/cold.c'), 'int cold;');
});

test('vfs store: storeFactory injection receives the target', async () => {
  const backing = new Map();
  const seen = [];
  const tinyc = await loadTinycWithNative(makeMock(), {
    target: 'aarch64-linux-gnu',
    storeFactory: (target) => {
      seen.push(target);
      return makeFakeFsStore(backing);
    },
  });
  assert.deepEqual(seen, ['aarch64-linux-gnu']);
  await tinyc.addFile('/x.c', 'int x;');
  assert.ok(backing.has('/x.c'));
});

// Minimal hand-rolled IndexedDB stub — just enough of the API for
// IndexedDbFsStore (open with upgrade, transactions, get/put/delete,
// a cursor), so the real IndexedDB code path runs in this suite too.
// Records live in a Map per database name, shared across opens.
function makeIndexedDbStub() {
  const databases = new Map();
  const later = (fn) => queueMicrotask(fn);
  function request(exec, onSettled) {
    const req = { result: undefined, error: null, onsuccess: null, onerror: null };
    later(() => {
      try {
        req.result = exec();
      } catch (err) {
        req.error = err;
      }
      if (req.error) req.onerror?.();
      else req.onsuccess?.();
      onSettled?.();
    });
    return req;
  }
  function makeDb(records) {
    return {
      objectStoreNames: { contains: () => true },
      createObjectStore() {},
      transaction() {
        const tx = { error: null, oncomplete: null, onerror: null, onabort: null };
        const settle = () => later(() => tx.oncomplete?.());
        tx.objectStore = () => ({
          get: (key) => request(() => records.get(key)),
          put: (value, key) => request(() => { records.set(key, value); }, settle),
          delete: (key) => request(() => { records.delete(key); }, settle),
          openCursor: () => {
            const entries = [...records.entries()];
            let i = 0;
            const req = { result: null, error: null, onsuccess: null, onerror: null };
            const step = () => later(() => {
              if (i < entries.length) {
                const [key, value] = entries[i++];
                req.result = { key, value, continue: step };
              } else {
                req.result = null;
              }
              req.onsuccess?.();
            });
            step();
            return req;
          },
        });
        return tx;
      },
      close() {},
    };
  }
  return {
    open(name) {
      if (!databases.has(name)) databases.set(name, new Map());
      const req = { result: null, error: null, onsuccess: null, onerror: null, onupgradeneeded: null };
      later(() => {
        req.result = makeDb(databases.get(name));
        req.onupgradeneeded?.();
        req.onsuccess?.();
      });
      return req;
    },
    _databases: databases,
  };
}

test('vfs store: IndexedDB backend persists per target when the environment has it', async () => {
  const stub = makeIndexedDbStub();
  globalThis.indexedDB = stub;
  try {
    const first = await loadTinycWithNative(makeMock());
    assert.equal(first.fs.storeKind, 'indexeddb');
    assert.ok(stub._databases.has('tinyc-web-fs-wasm32-wasi'));
    await first.addFile('/src/idb.c', 'int idb;');
    await first.addFile('/src/drop.c', 'int drop;');
    assert.equal(first.removeFile('/src/drop.c'), true);
    await first.whenIdle();

    const second = await loadTinycWithNative(makeMock());
    assert.deepEqual(second.listFiles('/src'), ['/src/idb.c']);
    assert.equal(await second.readTextFileAsync('/src/idb.c'), 'int idb;');

    // A different target gets its own database and sees nothing.
    const other = await loadTinycWithNative(makeMock(), { target: 'riscv64-linux-gnu' });
    assert.equal(other.hasFile('/src/idb.c'), false);
    assert.ok(stub._databases.has('tinyc-web-fs-riscv64-linux-gnu'));
  } finally {
    delete globalThis.indexedDB;
  }
});

// Direct record-level coverage of IndexedDbFsStore itself (the
// loadTinyc-level test above reaches it only through the virtual
// FS): put/get/overwrite/delete against the stub, the missing-key
// forms, the open-time index, and persistence across store
// instances over one database. The stub's records live in a Map
// shared by every open of the same name, mirroring a real
// database's lifetime.
test('vfs store: IndexedDbFsStore direct record operations', async () => {
  const stub = makeIndexedDbStub();
  globalThis.indexedDB = stub;
  try {
    const store = new IndexedDbFsStore('tinyc-web-fs-direct');
    assert.equal(store.kind, 'indexeddb');
    await store.open();
    assert.equal(store.index.size, 0);

    // Missing keys: get resolves to null, delete resolves quietly.
    assert.equal(await store.get('/missing.txt'), null);
    await store.delete('/missing.txt');

    const enc = new TextEncoder();
    await store.put('/a.txt', { bytes: enc.encode('alpha'), size: 5, mtime: 111 });
    await store.put('/dir/b.bin', { bytes: new Uint8Array([0, 1, 2, 255]), size: 4, mtime: 222 });
    const a = await store.get('/a.txt');
    assert.deepEqual(a.bytes, enc.encode('alpha'));
    assert.equal(a.size, 5);
    assert.equal(a.mtime, 111);

    // Overwrite replaces the whole record.
    await store.put('/a.txt', { bytes: enc.encode('alpha v2'), size: 8, mtime: 333 });
    const a2 = await store.get('/a.txt');
    assert.deepEqual(a2.bytes, enc.encode('alpha v2'));
    assert.equal(a2.size, 8);
    assert.equal(a2.mtime, 333);

    // A large record round-trips byte for byte.
    const big = new Uint8Array(3 * 1024 * 1024);
    for (let i = 0; i < big.length; i++) big[i] = i % 251;
    await store.put('/big.bin', { bytes: big, size: big.length, mtime: 444 });
    const bigBack = await store.get('/big.bin');
    assert.equal(bigBack.size, big.length);
    assert.deepEqual(bigBack.bytes, big);

    // Delete lands: the record is gone from get in the same
    // instance, not only after a reopen.
    await store.delete('/dir/b.bin');
    assert.equal(await store.get('/dir/b.bin'), null);
    await store.close();
  } finally {
    delete globalThis.indexedDB;
  }
});

test('vfs store: IndexedDbFsStore persists across store instances over one database', async () => {
  const stub = makeIndexedDbStub();
  globalThis.indexedDB = stub;
  try {
    const enc = new TextEncoder();
    const first = new IndexedDbFsStore('tinyc-web-fs-reopen');
    await first.open();
    await first.put('/keep.c', { bytes: enc.encode('int keep;'), size: 9, mtime: 555 });
    await first.put('/drop.c', { bytes: enc.encode('int drop;'), size: 9, mtime: 666 });
    await first.close();

    // A new instance rebuilds its index from the database: keys
    // with { size, mtime } only, no bytes in the index entries.
    const second = new IndexedDbFsStore('tinyc-web-fs-reopen');
    await second.open();
    assert.deepEqual([...second.index.keys()].sort(), ['/drop.c', '/keep.c']);
    assert.deepEqual(second.index.get('/keep.c'), { size: 9, mtime: 555 });
    assert.equal('bytes' in second.index.get('/keep.c'), false);
    assert.deepEqual((await second.get('/keep.c')).bytes, enc.encode('int keep;'));
    await second.delete('/drop.c');
    await second.close();

    // The delete is durable too: a third instance never sees it.
    const third = new IndexedDbFsStore('tinyc-web-fs-reopen');
    await third.open();
    assert.deepEqual([...third.index.keys()], ['/keep.c']);
    assert.equal(await third.get('/drop.c'), null);
    await third.close();

    // A different database name is a different database.
    const other = new IndexedDbFsStore('tinyc-web-fs-other');
    await other.open();
    assert.equal(other.index.size, 0);
    await other.close();
  } finally {
    delete globalThis.indexedDB;
  }
});

// One fixed operation script whose every observable result is
// collected as plain data, so the two backends can be held to
// identical behaviour. It stays within one open lifetime plus a
// reopen; what the reopen sees differs by design (the memory
// backend is volatile across store objects, IndexedDB is not), so
// the memory run reopens the same store object — the observable
// results of the operations themselves are what is compared.
async function storeTranscript(store, reopen) {
  const enc = new TextEncoder();
  const dec = new TextDecoder();
  const out = [];
  await store.open();
  out.push([...store.index.keys()].sort());
  out.push(await store.get('/missing.txt'));
  await store.delete('/missing.txt');
  await store.put('/a.txt', { bytes: enc.encode('alpha'), size: 5, mtime: 111 });
  await store.put('/dir/b.bin', { bytes: new Uint8Array([0, 1, 2, 255]), size: 4, mtime: 222 });
  const a1 = await store.get('/a.txt');
  out.push([dec.decode(a1.bytes), a1.size, a1.mtime]);
  const b1 = await store.get('/dir/b.bin');
  out.push([[...b1.bytes], b1.size, b1.mtime]);
  await store.put('/a.txt', { bytes: enc.encode('alpha v2'), size: 8, mtime: 333 });
  const a2 = await store.get('/a.txt');
  out.push([dec.decode(a2.bytes), a2.size, a2.mtime]);
  await store.delete('/dir/b.bin');
  out.push(await store.get('/dir/b.bin'));
  await store.close();
  const again = await reopen();
  await again.open();
  out.push([...again.index.keys()].sort());
  out.push(again.index.get('/a.txt'));
  const a3 = await again.get('/a.txt');
  out.push([dec.decode(a3.bytes), a3.size, a3.mtime]);
  await again.close();
  return out;
}

test('vfs store: memory and IndexedDB backends agree on the same operations', async () => {
  const stub = makeIndexedDbStub();
  globalThis.indexedDB = stub;
  try {
    const mem = new MemoryFsStore();
    const memTranscript = await storeTranscript(mem, async () => mem);
    const idb = new IndexedDbFsStore('tinyc-web-fs-consistency');
    const idbTranscript = await storeTranscript(
      idb,
      async () => new IndexedDbFsStore('tinyc-web-fs-consistency')
    );
    assert.deepEqual(idbTranscript, memTranscript);
  } finally {
    delete globalThis.indexedDB;
  }
});

test('vfs store: without IndexedDB the default backend is memory and works', async () => {
  // This suite runs in Node, which has no IndexedDB, so loadTinyc
  // falls back to the in-memory backend.
  const tinyc = await loadTinycWithNative(makeMock());
  assert.equal(tinyc.fs.storeKind, 'memory');
  await tinyc.addFile('/src/m.c', 'int m;');
  tinyc.addFileSync('/src/n.c', 'int n;');
  await tinyc.whenIdle();
  assert.equal(tinyc.readTextFile('/src/m.c'), 'int m;');
  assert.equal(tinyc.readTextFile('/src/n.c'), 'int n;');
});

// ---------------------------------------------------------------------
// Module FS backend: the WasmFS OPFS mount attempt (fsBackend)
// ---------------------------------------------------------------------

// Run `fn` with globals that make the environment look like a Web
// Worker (the OPFS mount attempt is gated on a worker context).
async function withWorkerGlobals(fn) {
  class FakeWorkerGlobalScope {}
  const hadWGS = 'WorkerGlobalScope' in globalThis;
  const hadSelf = 'self' in globalThis;
  const savedWGS = globalThis.WorkerGlobalScope;
  const savedSelf = globalThis.self;
  globalThis.WorkerGlobalScope = FakeWorkerGlobalScope;
  globalThis.self = Object.create(FakeWorkerGlobalScope.prototype);
  try {
    return await fn();
  } finally {
    if (hadWGS) globalThis.WorkerGlobalScope = savedWGS;
    else delete globalThis.WorkerGlobalScope;
    if (hadSelf) globalThis.self = savedSelf;
    else delete globalThis.self;
  }
}

// An Emscripten-shaped native module: ccall present (so the bridge
// is in emscripten mode) plus a recording fake FS.
function makeFakeEmscripten(overrides = {}) {
  const nativeFiles = new Map();
  const native = {
    nativeFiles,
    FS: {
      mkdirTree() {},
      writeFile(p, bytes) { nativeFiles.set(p, bytes); },
      readFile(p) {
        if (!nativeFiles.has(p)) throw new Error(`no such file: ${p}`);
        return nativeFiles.get(p);
      },
      unlink(p) { nativeFiles.delete(p); },
    },
    ccall() { throw new Error('ccall must not be reached'); },
  };
  return Object.assign(native, overrides);
}

test('fsBackend: mock instances report memory', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  assert.equal(tinyc.fsBackend, 'memory');
});

test('fsBackend: emscripten module without the wasmfs exports falls back, mirroring intact', async () => {
  const fake = makeFakeEmscripten();
  const tinyc = await loadTinycWithNative(fake);
  assert.equal(tinyc.nativeMode, 'emscripten');
  assert.equal(tinyc.fsBackend, 'memory');
  // The failed attempt does not disturb the FS mirroring.
  tinyc.addFileSync('/src/main.c', 'int main() {}');
  assert.ok(fake.nativeFiles.has('/src/main.c'));
});

test('fsBackend: a worker-context module with working wasmfs exports mounts OPFS once', async () => {
  await withWorkerGlobals(async () => {
    const ccalls = [];
    const fake = makeFakeEmscripten({
      _wasmfs_create_opfs_backend() {},
      _wasmfs_create_directory() {},
      async ccall(name, _returnType, _argTypes, args) {
        ccalls.push([name, args]);
        return name === 'wasmfs_create_opfs_backend' ? 4242 : 0;
      },
    });
    const tinyc = await loadTinycWithNative(fake);
    assert.equal(tinyc.fsBackend, 'opfs');
    assert.deepEqual(
      ccalls.map((c) => c[0]),
      ['wasmfs_create_opfs_backend', 'wasmfs_create_directory']
    );
    assert.deepEqual(ccalls[1][1], ['/opfs', 0o777, 4242]);
    // A second load of the same module reuses the outcome and does
    // not mount again.
    const again = await loadTinycWithNative(fake);
    assert.equal(again.fsBackend, 'opfs');
    assert.equal(ccalls.length, 2);
  });
});

test('fsBackend: a failing OPFS mount attempt falls back to memory without throwing', async () => {
  await withWorkerGlobals(async () => {
    const throwing = makeFakeEmscripten({
      _wasmfs_create_opfs_backend() {},
      _wasmfs_create_directory() {},
      async ccall(name) {
        if (name === 'wasmfs_create_opfs_backend') throw new Error('no OPFS');
        return 0;
      },
    });
    const tinyc = await loadTinycWithNative(throwing);
    assert.equal(tinyc.fsBackend, 'memory');

    const denied = makeFakeEmscripten({
      _wasmfs_create_opfs_backend() {},
      _wasmfs_create_directory() {},
      async ccall(name) {
        return name === 'wasmfs_create_opfs_backend' ? 7 : -13;
      },
    });
    const tinyc2 = await loadTinycWithNative(denied);
    assert.equal(tinyc2.fsBackend, 'memory');
  });
});

test('fsBackend: a backend that traps on first use falls back to memory', async () => {
  await withWorkerGlobals(async () => {
    // The mount itself succeeds; the backend's operations throw on
    // first use, like the WasmFS OPFS backend of a build whose
    // async operations have nothing to suspend into. The probe in
    // the mount attempt must absorb that and leave the instance on
    // the memory backend, with mirroring rooted at the module FS
    // root exactly as if no mount had happened.
    const fake = makeFakeEmscripten({
      _wasmfs_create_opfs_backend() {},
      _wasmfs_create_directory() {},
      async ccall(name) {
        return name === 'wasmfs_create_opfs_backend' ? 4242 : 0;
      },
    });
    const serve = fake.FS.writeFile;
    fake.FS.writeFile = (p, bytes) => {
      if (p.startsWith('/opfs/')) throw new Error('RuntimeError: unreachable');
      serve(p, bytes);
    };
    fake.FS.readFile = (p) => {
      if (p.startsWith('/opfs/')) throw new Error('RuntimeError: unreachable');
      if (!fake.nativeFiles.has(p)) throw new Error(`no such file: ${p}`);
      return fake.nativeFiles.get(p);
    };
    const tinyc = await loadTinycWithNative(fake);
    assert.equal(tinyc.fsBackend, 'memory');
    tinyc.addFileSync('/src/main.c', 'int main() {}');
    assert.ok(fake.nativeFiles.has('/src/main.c'));
    assert.ok(![...fake.nativeFiles.keys()].some((p) => p.startsWith('/opfs/')));
  });
});

test('fsBackend: a flavor module mounts through its in-module mount exports', async () => {
  await withWorkerGlobals(async () => {
    let mounts = 0;
    const fake = makeFakeEmscripten({
      _tinyc_opfs_mount() { mounts += 1; return 0; },
      _tinyc_opfs_mount_status() { return 2; },
      _tinyc_opfs_mount_result() { return 0; },
    });
    const tinyc = await loadTinycWithNative(fake);
    assert.equal(tinyc.fsBackend, 'opfs');
    assert.equal(mounts, 1);
    // The mirrored working set is rooted at the mount point.
    tinyc.addFileSync('/src/main.c', 'int main() {}');
    assert.ok(fake.nativeFiles.has('/opfs/src/main.c'));
    // A second load of the same module reuses the outcome and
    // does not mount again.
    const again = await loadTinycWithNative(fake);
    assert.equal(again.fsBackend, 'opfs');
    assert.equal(mounts, 1);
  });
});

test('fsBackend: a flavor module whose mount reports failure falls back to memory', async () => {
  await withWorkerGlobals(async () => {
    const fake = makeFakeEmscripten({
      _tinyc_opfs_mount() { return 0; },
      _tinyc_opfs_mount_status() { return 2; },
      _tinyc_opfs_mount_result() { return -20; },
    });
    const tinyc = await loadTinycWithNative(fake);
    assert.equal(tinyc.fsBackend, 'memory');
    tinyc.addFileSync('/src/main.c', 'int main() {}');
    assert.ok(fake.nativeFiles.has('/src/main.c'));
  });
});

// ---------------------------------------------------------------------
// OPFS path translation: with the OPFS backend mounted, every path
// that crosses into the native module is rooted at /opfs
// ---------------------------------------------------------------------

// An Emscripten-shaped module whose WasmFS OPFS mount succeeds:
// the wasmfs exports are present, ccall serves the mount and the
// tcc_* calls, the fake FS records files by their module-side path,
// _tinyc_main decodes argv out of the fake heap, and tcc_output_file
// "writes" the product (native.productBytes) at the path it is
// given, like TCC would.
function makeOpfsEmscripten(overrides = {}) {
  const nativeFiles = new Map();
  const ccalls = [];
  const heap = new Uint8Array(1 << 16);
  let heapTop = 8;
  const native = {
    nativeFiles,
    ccalls,
    mainArgv: null,
    productBytes: new Uint8Array([0xde, 0xad]),
    HEAPU8: heap,
    FS: {
      mkdirTree() {},
      writeFile(p, bytes) { nativeFiles.set(p, bytes); },
      readFile(p) {
        if (!nativeFiles.has(p)) throw new Error(`no such file: ${p}`);
        return nativeFiles.get(p);
      },
      unlink(p) { if (!nativeFiles.delete(p)) throw new Error(`no such file: ${p}`); },
    },
    _malloc(n) { const p = heapTop; heapTop += n; return p; },
    _free() {},
    _tinyc_main(argc, argvPtr) {
      const view = new DataView(heap.buffer);
      const dec = new TextDecoder();
      const argv = [];
      for (let i = 0; i < argc; i++) {
        const ptr = view.getUint32(argvPtr + i * 4, true);
        let end = ptr;
        while (heap[end] !== 0) end++;
        argv.push(dec.decode(heap.subarray(ptr, end)));
      }
      native.mainArgv = argv;
      return 0;
    },
    _wasmfs_create_opfs_backend() {},
    _wasmfs_create_directory() {},
    _tcc_new() {},
    _tcc_delete() {},
    _tcc_set_lib_path() {},
    _tcc_set_options() {},
    _tcc_add_include_path() {},
    _tcc_add_sysinclude_path() {},
    _tcc_add_library_path() {},
    _tcc_add_library() {},
    _tcc_add_file() {},
    _tcc_compile_string() {},
    _tcc_set_output_type() {},
    _tcc_output_file() {},
    ccall(name, _returnType, _argTypes, args) {
      ccalls.push([name, args]);
      if (name === 'wasmfs_create_opfs_backend') return 4242;
      if (name === 'wasmfs_create_directory') return 0;
      if (name === 'tcc_new') return 111;
      if (name === 'tcc_output_file') nativeFiles.set(args[1], native.productBytes);
      return 0;
    },
  };
  return Object.assign(native, overrides);
}

test('opfs paths: mirror, state paths, product read-back and unlink all land under /opfs', async () => {
  await withWorkerGlobals(async () => {
    const fake = makeOpfsEmscripten();
    const tinyc = await loadTinycWithNative(fake);
    assert.equal(tinyc.fsBackend, 'opfs');
    const ccallsNamed = (name) => fake.ccalls.filter((c) => c[0] === name);

    // Mirroring writes under the prefix, never at the root path.
    tinyc.addFileSync('/src/main.c', 'int main() {}');
    assert.ok(fake.nativeFiles.has('/opfs/src/main.c'));
    assert.equal(fake.nativeFiles.has('/src/main.c'), false);

    // Registered include dirs reach tcc_add_include_path relocated.
    tinyc.registerIncludeDir('/deps');
    const state = tinyc.createState();
    assert.deepEqual(
      ccallsNamed('tcc_add_include_path').map((c) => c[1]),
      [[111, '/opfs/deps']]
    );

    // The path handed to tcc_add_file is the module-side location.
    state.addFile('/src/main.c');
    assert.deepEqual(
      ccallsNamed('tcc_add_file').map((c) => c[1]),
      [[111, '/opfs/src/main.c']]
    );

    // The other path registrations relocate the same way.
    state.addSysincludePath('/sysinc');
    state.addLibraryPath('/libs');
    state.setLibPath('/sysroot');
    assert.deepEqual(ccallsNamed('tcc_add_sysinclude_path')[0][1], [111, '/opfs/sysinc']);
    assert.deepEqual(ccallsNamed('tcc_add_library_path')[0][1], [111, '/opfs/libs']);
    assert.deepEqual(ccallsNamed('tcc_set_lib_path')[0][1], [111, '/opfs/sysroot']);

    // TCC writes the product under the prefix; exportFile reads it
    // back from there and files it under the canonical path.
    state.outputFile('/out/prog.o');
    assert.deepEqual(ccallsNamed('tcc_output_file')[0][1], [111, '/opfs/out/prog.o']);
    assert.deepEqual(tinyc.exportFile('/out/prog.o'), new Uint8Array([0xde, 0xad]));
    assert.ok(tinyc.hasFile('/out/prog.o'));

    // exportFileAsync takes the same translated native read for a
    // product that exists only inside the module.
    fake.nativeFiles.set('/opfs/out/async.o', new Uint8Array([1, 2]));
    assert.deepEqual(await tinyc.exportFileAsync('/out/async.o'), new Uint8Array([1, 2]));
    assert.ok(tinyc.hasFile('/out/async.o'));

    // removeFile unlinks the prefixed mirror.
    assert.equal(tinyc.removeFile('/src/main.c'), true);
    assert.equal(fake.nativeFiles.has('/opfs/src/main.c'), false);
    state.delete();
  });
});

test('opfs paths: state.run reads the product back from under the prefix', async () => {
  await withWorkerGlobals(async () => {
    const fake = makeOpfsEmscripten({ productBytes: WASM_HELLO });
    const outChunks = [];
    const tinyc = await loadTinycWithNative(fake, {
      io: { out: (t) => outChunks.push(t), err: () => {} },
    });
    assert.equal(tinyc.fsBackend, 'opfs');
    const state = tinyc.createState();
    const rc = state.run([]);
    assert.equal(rc, 7); // the product's proc_exit(7)
    assert.equal(outChunks.join(''), 'hello from wasm\n');
    state.delete();
  });
});

test('run modes: an unknown mode is rejected by name', async () => {
  await withWorkerGlobals(async () => {
    const fake = makeOpfsEmscripten({ productBytes: WASM_HELLO });
    const tinyc = await loadTinycWithNative(fake);
    const state = tinyc.createState();
    assert.throws(() => state.run([], { mode: 'sideways' }),
      /unknown run mode: sideways/);
    state.delete();
  });
});

test('run modes: in-process is the default and matches an explicit mode', async () => {
  await withWorkerGlobals(async () => {
    const fake = makeOpfsEmscripten({ productBytes: WASM_HELLO });
    const tinyc = await loadTinycWithNative(fake);
    const state = tinyc.createState();
    assert.equal(state.run([]), 7);
    assert.equal(state.run([], { mode: 'in-process' }), 7);
    state.delete();
  });
});

test('run modes: subprocess delegates to a Worker (unavailable in this harness)', async () => {
  await withWorkerGlobals(async () => {
    const fake = makeOpfsEmscripten({ productBytes: WASM_HELLO });
    const tinyc = await loadTinycWithNative(fake);
    const state = tinyc.createState();
    // Node has no Worker global here: the delegation must fail
    // with the TinycWorker availability error, not silently run
    // in-process.
    await assert.rejects(
      state.run([], { mode: 'subprocess' }),
      /TinycWorker needs the Worker API/);
    state.delete();
  });
});

test('opfs paths: callMain argv is relocated under /opfs', async () => {
  await withWorkerGlobals(async () => {
    const fake = makeOpfsEmscripten();
    const tinyc = await loadTinycWithNative(fake);
    const rc = tinyc.callMain(
      ['-c', '/src/main.c', '-o', '/out/main.o', '-I/inc', '-L', '/libs', '-lm']
    );
    assert.equal(rc, 0);
    assert.deepEqual(fake.mainArgv, [
      '/opfs' + VIRTUAL_BIN_PATH,
      '-nostdlib', // the runnable target's callMain default: not a path, untouched
      '-c', '/opfs/src/main.c',
      '-o', '/opfs/out/main.o',
      '-I/opfs/inc',
      '-L', '/opfs/libs',
      '-lm', // a library name, not a path: untouched
    ]);
    // Joined -o and relative paths relocate through normalization.
    tinyc.callMain(['-oout/rel.o', 'src/rel.c']);
    assert.deepEqual(fake.mainArgv, [
      '/opfs' + VIRTUAL_BIN_PATH,
      '-nostdlib',
      '-o/opfs/out/rel.o',
      '/opfs/src/rel.c',
    ]);
  });
});

test('opfs paths: compileFile #line keeps the canonical virtual path', async () => {
  await withWorkerGlobals(async () => {
    const fake = makeOpfsEmscripten();
    const tinyc = await loadTinycWithNative(fake);
    tinyc.addFileSync('/src/a.c', 'int a;\n');
    const state = tinyc.createState();
    state.compileFile('/src/a.c');
    const src = fake.ccalls.filter((c) => c[0] === 'tcc_compile_string')[0][1][1];
    assert.ok(src.startsWith('#line 1 "/src/a.c"\n'));
    state.delete();
  });
});

test('opfs paths: memory backend keeps module-side paths byte-identical', async () => {
  // Same module shape but no worker globals: the OPFS mount is not
  // attempted, the backend stays memory, and nothing is relocated.
  const fake = makeOpfsEmscripten();
  const tinyc = await loadTinycWithNative(fake);
  assert.equal(tinyc.fsBackend, 'memory');
  tinyc.addFileSync('/src/main.c', 'int main() {}');
  assert.ok(fake.nativeFiles.has('/src/main.c'));
  const rc = tinyc.callMain(['-o', 'a.out', 'a.c']);
  assert.equal(rc, 0);
  assert.deepEqual(fake.mainArgv, [VIRTUAL_BIN_PATH, '-nostdlib', '-o', 'a.out', 'a.c']);
});

// ---------------------------------------------------------------------
// Include dirs and state wiring
// ---------------------------------------------------------------------

test('registerIncludeDir reaches tcc_add_include_path on createState', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  tinyc.registerIncludeDir('/deps/include');
  tinyc.registerIncludeDir('/deps/include'); // duplicate is a no-op
  const state = tinyc.createState();
  const inc = callsNamed(mock, 'tcc_add_include_path');
  assert.equal(inc.length, 1);
  assert.equal(inc[0][2], '/deps/include');
  state.compileString('int x;');
  const compiled = callsNamed(mock, 'tcc_compile_string');
  assert.equal(compiled.length, 1);
  assert.equal(compiled[0][2], 'int x;');
  state.delete();
  assert.equal(callsNamed(mock, 'tcc_delete').length, 1);
});

test('compileFile feeds virtual FS content with a #line marker', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  tinyc.addFileSync('/src/a.c', 'int a;\n');
  const state = tinyc.createState();
  state.compileFile('/src/a.c');
  const src = callsNamed(mock, 'tcc_compile_string')[0][2];
  assert.ok(src.startsWith('#line 1 "/src/a.c"\n'));
  assert.ok(src.includes('int a;'));
  state.delete();
});

// ---------------------------------------------------------------------
// setOptions routing
//
// Before this routing existed, setOptions handed its whole string
// to tcc_set_options, where an -l name was queued as a deferred
// input file (a queue only the command-line driver consumes, so
// the library silently never linked) and the path options' values
// reached the native module unrelocated (silently wrong under the
// OPFS backend). These tests pin the routed behavior at the mock
// boundary; the real-module behavior is covered by the browser
// consumer test.
// ---------------------------------------------------------------------

/** The strings handed to tcc_set_options other than createState's
 *  own '-nostdlib' setup call. */
const forwardedOptionStrings = (mock) =>
  callsNamed(mock, 'tcc_set_options').map((c) => c[2])
    .filter((s) => s !== '-nostdlib');

test('setOptions: -I/-isystem/-L/-B route to the path methods in joined and separate form', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  state.setOptions('-I/inc -isystem /sysinc -L/libs -B /base');
  state.setOptions('-I/inc2 -isystem/sysinc2 -L/libs2 -B/base2');
  assert.deepEqual(
    callsNamed(mock, 'tcc_add_include_path').map((c) => c[2]), ['/inc', '/inc2']);
  assert.deepEqual(
    callsNamed(mock, 'tcc_add_sysinclude_path').map((c) => c[2]), ['/sysinc', '/sysinc2']);
  assert.deepEqual(
    callsNamed(mock, 'tcc_add_library_path').map((c) => c[2]), ['/libs', '/libs2']);
  assert.deepEqual(
    callsNamed(mock, 'tcc_set_lib_path').map((c) => c[2]), ['/base', '/base2']);
  assert.deepEqual(forwardedOptionStrings(mock), []);
  state.delete();
});

test('setOptions: -D/-U route to define/undefine with the native value rules', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  state.setOptions('-DFOO=42 -DBAR -D EMPTY= -UFOO2 -U FOO3');
  // No '=' defines as "1"; a trailing '=' defines as the empty
  // string — the same values tcc_define_symbol derives natively.
  assert.deepEqual(
    callsNamed(mock, 'tcc_define_symbol').map((c) => [c[2], c[3]]),
    [['FOO', '42'], ['BAR', '1'], ['EMPTY', '']]);
  assert.deepEqual(
    callsNamed(mock, 'tcc_undefine_symbol').map((c) => c[2]), ['FOO2', 'FOO3']);
  state.delete();
});

test('setOptions: -l is queued and added when the product is formed, after compilation', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  state.setOptions('-L/libs -lfoo -l bar');
  assert.deepEqual(
    callsNamed(mock, 'tcc_add_library_path').map((c) => c[2]), ['/libs']);
  // Not yet: a library is pulled for the symbols undefined when it
  // is added, and nothing is compiled yet.
  assert.equal(callsNamed(mock, 'tcc_add_library').length, 0);
  state.compileString('int x;');
  state.outputFile('/out.o');
  assert.deepEqual(
    callsNamed(mock, 'tcc_add_library').map((c) => c[2]), ['foo', 'bar']);
  const order = mock.calls.map((c) => c[0]);
  assert.ok(order.indexOf('tcc_add_library') > order.indexOf('tcc_compile_string'));
  assert.ok(order.lastIndexOf('tcc_add_library') < order.indexOf('tcc_output_file'));
  // The queue is consumed: a second product adds nothing again.
  state.outputFile('/out2.o');
  assert.equal(callsNamed(mock, 'tcc_add_library').length, 2);
  state.delete();
});

test('setOptions: relocate() also applies the queued -l names', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  state.setOptions('-lm');
  state.compileString('int x;');
  state.relocate();
  assert.deepEqual(
    callsNamed(mock, 'tcc_add_library').map((c) => c[2]), ['m']);
  state.delete();
});

test('setOptions: a queued -l that cannot be found fails when the product is formed', async () => {
  const mock = makeMock();
  mock.tcc_add_library = (h, l) => {
    mock.calls.push(['tcc_add_library', h, l]);
    return -2;
  };
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  state.setOptions('-lnope');
  state.compileString('int x;');
  assert.throws(() => state.outputFile('/out.o'),
    /tcc_add_library failed with code -2/);
  state.delete();
});

test('setOptions: -c/-shared select the output type here and stay out of the recording', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  state.setOptions('-shared');
  assert.deepEqual(
    callsNamed(mock, 'tcc_set_output_type').map((c) => c[2]), [TCC_OUTPUT.DLL]);
  state.setOptions('-c -I/inc');
  assert.deepEqual(
    callsNamed(mock, 'tcc_set_output_type').map((c) => c[2]),
    [TCC_OUTPUT.DLL, TCC_OUTPUT.OBJ]);
  // run() replays the recorded operations with its own output
  // type, so the recording carries only the non-form remainder.
  assert.deepEqual(
    state._ops.filter((op) => op.kind === 'options').map((op) => op.value),
    ['-I/inc']);
  state.delete();
});

test('setOptions: options that cannot take effect on a state throw by name', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  assert.throws(() => state.setOptions('-o out.wasm'), /-o cannot take effect on a state/);
  assert.throws(() => state.setOptions('-oout.wasm'), /-o cannot take effect on a state/);
  assert.throws(() => state.setOptions('-E'), /-E selects an output form a state does not have/);
  assert.throws(() => state.setOptions('-r'), /-r selects an output form a state does not have/);
  assert.throws(() => state.setOptions('main.c'), /"main\.c" is not an option/);
  assert.throws(() => state.setOptions('--'), /"--" is not an option/);
  assert.throws(() => state.setOptions('-I'), /option -I needs an argument/);
  assert.throws(() => state.setOptions('-l'), /option -l needs an argument/);
  assert.throws(() => state.setOptions('-x'), /option -x needs an argument/);
  assert.throws(() => state.setOptions('-DMSG="unterminated'), /unterminated double quote/);
  // A string that throws has applied nothing.
  assert.equal(callsNamed(mock, 'tcc_add_include_path').length, 0);
  assert.equal(callsNamed(mock, 'tcc_add_library').length, 0);
  state.delete();
});

test('setOptions: a native refusal (wasm32 -g) throws, is not recorded, and leaves the state usable', async () => {
  // The wasm32 native module refuses -g at option time: it sends
  // the refusal text through the error channel and returns -1.
  // The glue must surface that as a throw, keep the diagnostic on
  // the err channel, and neither record the refused options for
  // run() replay nor leave the state wedged.
  const mock = makeMock();
  mock.tcc_set_options = (h, s) => {
    mock.calls.push(['tcc_set_options', h, s]);
    if (/(^|\s)-g/.test(s)) {
      mock.errorFunc(null,
        'tcc: error: wasm: debug information (-g) is not supported ' +
        'for the wasm32 target');
      return -1;
    }
    return 0;
  };
  const errChunks = [];
  const tinyc = await loadTinycWithNative(mock, {
    io: { err: (t) => errChunks.push(t) },
  });
  const state = tinyc.createState();
  assert.throws(() => state.setOptions('-g'),
    /tcc_set_options failed with code -1/);
  assert.match(errChunks.join(''),
    /wasm: debug information \(-g\) is not supported for the wasm32 target/);
  assert.deepEqual(
    state._ops.filter((op) => op.kind === 'options'), []);
  // The same state compiles and outputs right after the refusal.
  state.setOptions('-nostdlib');
  state.compileString('int main() { return 42; }');
  state.outputFile('/out.wasm');
  state.delete();
  // And a fresh state on the same instance is unaffected.
  const again = tinyc.createState();
  again.setOptions('-nostdlib');
  again.compileString('int x;');
  again.delete();
});

test('setOptions: other options are forwarded, values paired and quoting preserved', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  state.setOptions('-g -O2 -x c -MF /out.d -Wl,--export-all');
  assert.deepEqual(forwardedOptionStrings(mock),
    ['-g -O2 -x c -MF /out.d -Wl,--export-all']);
  // A forwarded value containing a space is re-quoted, so the
  // native splitter hands the parser the same token.
  state.setOptions('-include "my header.h"');
  assert.deepEqual(forwardedOptionStrings(mock),
    ['-g -O2 -x c -MF /out.d -Wl,--export-all', '-include "my header.h"']);
  // A define whose value contains a space (the splitter's
  // quoting) defines the macro with that value.
  state.setOptions('-DMSG="a b"');
  assert.deepEqual(
    callsNamed(mock, 'tcc_define_symbol').map((c) => [c[2], c[3]]),
    [['MSG', 'a b']]);
  state.delete();
});

test('setOptions: -Wl,-stack= / -Wl,-z,stack-size= forward to tcc_set_options as written', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  // The wasm guest stack size rides the generic -Wl, channel:
  // the tokens are neither routed, queued nor rejected here —
  // they reach tcc_set_options unchanged, where the wasm target's
  // linker-option parser applies them.
  state.setOptions('-Wl,-stack=262144');
  state.setOptions('-Wl,-z,stack-size=262144');
  assert.deepEqual(forwardedOptionStrings(mock),
    ['-Wl,-stack=262144', '-Wl,-z,stack-size=262144']);
  state.delete();
});

test('setOptions: routed paths are relocated under the OPFS prefix like the methods\u2019 own', async () => {
  await withWorkerGlobals(async () => {
    const fake = makeOpfsEmscripten();
    const tinyc = await loadTinycWithNative(fake);
    assert.equal(tinyc.fsBackend, 'opfs');
    const ccallsNamed = (name) => fake.ccalls.filter((c) => c[0] === name);
    const state = tinyc.createState();
    state.setOptions('-I/inc -L/libs -lfoo');
    assert.deepEqual(
      ccallsNamed('tcc_add_include_path').map((c) => c[1]), [[111, '/opfs/inc']]);
    assert.deepEqual(
      ccallsNamed('tcc_add_library_path').map((c) => c[1]), [[111, '/opfs/libs']]);
    assert.equal(ccallsNamed('tcc_add_library').length, 0);
    state.outputFile('/out.o');
    assert.deepEqual(
      ccallsNamed('tcc_add_library').map((c) => c[1]), [[111, 'foo']]);
    state.delete();
  });
});

// ---------------------------------------------------------------------
// IO routing
// ---------------------------------------------------------------------

/** Load through the envelope path with a stub fetch serving a
 *  compiler envelope whose glue factory records the opts it is
 *  called with and returns `mock`. Resolves to the factory opts. */
async function loadViaEnvelopeCapturingFactory(mock, loadOpts = {}) {
  const glue = `export default function factory(opts) {
    globalThis.__IO_FACTORY_OPTS__ = opts;
    return globalThis.__IO_MOCK__;
  }`;
  globalThis.__IO_MOCK__ = mock;
  const prevFetch = globalThis.fetch;
  globalThis.fetch = async () => ({
    ok: true,
    status: 200,
    text: async () => envelopeText('tcc-riscv64-linux-gnu', {
      glue,
      wasm: Buffer.from([0, 97, 115, 109]).toString('base64'),
    }),
  });
  try {
    await loadTinyc({
      target: 'riscv64-linux-gnu',
      transport: 'fetch',
      fsStore: makeFakeFsStore(new Map()),
      ...loadOpts,
    });
    return globalThis.__IO_FACTORY_OPTS__;
  } finally {
    globalThis.fetch = prevFetch;
    delete globalThis.__IO_MOCK__;
    delete globalThis.__IO_FACTORY_OPTS__;
    clearTargetModuleCache();
  }
}

test('io: Emscripten print/printErr wiring routes to custom io', async () => {
  const mock = makeMock();
  const outChunks = [];
  const errChunks = [];
  const captured = await loadViaEnvelopeCapturingFactory(mock, {
    io: { out: (t) => outChunks.push(t), err: (t) => errChunks.push(t) },
  });
  captured.print('hello');
  captured.printErr('oops');
  assert.deepEqual(outChunks, ['hello\n']);
  assert.deepEqual(errChunks, ['oops\n']);
});

test('io: default wiring lands on console', async () => {
  const mock = makeMock();
  const captured = await loadViaEnvelopeCapturingFactory(mock);
  const logged = [];
  const origLog = console.log;
  console.log = (line) => logged.push(line);
  try {
    captured.print('to-console');
  } finally {
    console.log = origLog;
  }
  assert.deepEqual(logged, ['to-console']);
});

/** The envelope content a loadModule hook returns for `target`:
 *  a compiler envelope whose glue factory hands back `mock`,
 *  stashed on globalThis under `stashKey` (the same capture
 *  technique as loadViaEnvelopeCapturingFactory). */
function hookEnvelope(target, mock, stashKey) {
  globalThis[stashKey] = mock;
  return envelopeText(`tcc-${target}`, {
    glue: `export default function factory() { return globalThis[${JSON.stringify(stashKey)}]; }`,
    wasm: Buffer.from([0, 97, 115, 109]).toString('base64'),
  });
}

test('loadTinyc: module-supplying options are not read; the module is built from the envelope the loadModule hook returns', async () => {
  const mock = makeMock();
  const boobyTrap = () => { throw new Error('a module-supplying option was read'); };
  try {
    const tinyc = await loadTinyc({
      loadModule: async (target) => hookEnvelope(target, mock, '__HOOK_MOCK__'),
      createModule: boobyTrap,
      wasmExports: new Proxy({}, { get: boobyTrap }),
      module: new Proxy({}, { get: boobyTrap }),
      wasmUrl: 'https://example.invalid/unused.wasm',
      fsStore: makeFakeFsStore(new Map()),
    });
    assert.equal(tinyc.target, DEFAULT_TARGET);
    const state = tinyc.createState();
    state.compileString('int x;');
    assert.equal(callsNamed(mock, 'tcc_compile_string').length, 1);
    state.delete();
  } finally {
    delete globalThis.__HOOK_MOCK__;
    clearTargetModuleCache();
  }
});

test('loadTinyc: a loadModule hook returning a module object is rejected by name', async () => {
  const mock = makeMock();
  try {
    await assert.rejects(
      loadTinyc({
        loadModule: async () => mock,
        fsStore: makeFakeFsStore(new Map()),
      }),
      /loadModule hook .* must return the asset envelope's content/);
    clearTargetModuleCache();
    // Content that is not an envelope is a named parse failure,
    // never a fallback to some other load path.
    await assert.rejects(
      loadTinyc({
        loadModule: async () => 'this is not an envelope',
        fsStore: makeFakeFsStore(new Map()),
      }),
      /asset envelope .* is not in the envelope form/);
  } finally {
    clearTargetModuleCache();
  }
});

test('loadTinyc: the loadModule hook may return the envelope as bytes', async () => {
  const mock = makeMock();
  const text = hookEnvelope(DEFAULT_TARGET, mock, '__HOOK_MOCK__');
  try {
    for (const content of [
      new TextEncoder().encode(text),
      new TextEncoder().encode(text).buffer,
    ]) {
      clearTargetModuleCache();
      const tinyc = await loadTinyc({
        loadModule: async () => content,
        fsStore: makeFakeFsStore(new Map()),
      });
      assert.equal(tinyc.target, DEFAULT_TARGET);
    }
    clearTargetModuleCache();
    const tinyc = await loadTinyc({
      loadModule: async () => new TextEncoder().encode(text),
      fsStore: makeFakeFsStore(new Map()),
    });
    const state = tinyc.createState();
    state.compileString('int x;');
    assert.equal(callsNamed(mock, 'tcc_compile_string').length, 1);
    state.delete();
  } finally {
    delete globalThis.__HOOK_MOCK__;
    clearTargetModuleCache();
  }
});

test('io: state error callback routes to err io', async () => {
  const mock = makeMock();
  const errChunks = [];
  const tinyc = await loadTinycWithNative(mock, {
    io: { err: (t) => errChunks.push(t) },
  });
  const state = tinyc.createState();
  assert.equal(typeof mock.errorFunc, 'function');
  mock.errorFunc(null, 'something broke');
  assert.deepEqual(errChunks, ['something broke\n']);
  state.delete();
});

// ---------------------------------------------------------------------
// callMain argv assembly
// ---------------------------------------------------------------------

test('callMain: argv assembled with virtual bin path, tinyc_main preferred', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  const rc = tinyc.callMain(['-o', 'a.out', 'a.c']);
  assert.equal(rc, 7); // tinyc_main's return, not main's
  assert.equal(callsNamed(mock, 'main').length, 0);
  const entry = callsNamed(mock, 'tinyc_main')[0];
  assert.equal(entry[1], 5); // argc includes argv[0] and the -nostdlib default
  assert.deepEqual(entry[2], [VIRTUAL_BIN_PATH, '-nostdlib', '-o', 'a.out', 'a.c']);
});

test('callMain: falls back to main when tinyc_main is absent', async () => {
  const mock = makeMock({ tinyc_main: undefined });
  const tinyc = await loadTinycWithNative(mock);
  const rc = tinyc.callMain(['-v']);
  assert.equal(rc, 3);
  const entry = callsNamed(mock, 'main')[0];
  // "-v" names no input file, so no instance defaults lead the
  // argv (see the defaults tests below).
  assert.deepEqual(entry[2], [VIRTUAL_BIN_PATH, '-v']);
});

test('callMain: missing main export throws a named error', async () => {
  const mock = makeMock({ tinyc_main: undefined, main: undefined });
  const tinyc = await loadTinycWithNative(mock);
  assert.throws(
    () => tinyc.callMain([]),
    (err) => err instanceof TinycMissingExportError && err.exportName === 'main'
  );
});

test('callMain: instance defaults lead argv (-nostdlib, registered include dirs)', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  tinyc.registerIncludeDir('/deps/include');
  tinyc.registerIncludeDir('/more/include');
  const rc = tinyc.callMain(['-c', 'a.c', '-o', 'a.o']);
  assert.equal(rc, 7);
  const entry = callsNamed(mock, 'tinyc_main')[0];
  assert.deepEqual(entry[2], [
    VIRTUAL_BIN_PATH, '-nostdlib',
    '-I/deps/include', '-I/more/include',
    '-c', 'a.c', '-o', 'a.o',
  ]);
});

test('callMain: a span naming no input file gets no defaults', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  tinyc.registerIncludeDir('/deps/include');
  // "--version" compiles nothing: the injected defaults would
  // turn tcc's version print (exit 0) into a "no input files"
  // error (exit 1), so the arguments pass through untouched.
  const rc = tinyc.callMain(['--version']);
  assert.equal(rc, 7);
  const entry = callsNamed(mock, 'tinyc_main')[0];
  assert.deepEqual(entry[2], [VIRTUAL_BIN_PATH, '--version']);
});

test('callMain: defaults the caller already named are not repeated', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  tinyc.registerIncludeDir('/deps/include');
  tinyc.registerIncludeDir('/sys/include');
  const rc = tinyc.callMain(
    ['-nostdlib', '-I', '/deps/include', '-isystem/sys/include', '-c', 'a.c']);
  assert.equal(rc, 7);
  const entry = callsNamed(mock, 'tinyc_main')[0];
  assert.deepEqual(entry[2], [
    VIRTUAL_BIN_PATH,
    '-nostdlib', '-I', '/deps/include', '-isystem/sys/include', '-c', 'a.c',
  ]);
});

test('callMain: URL guard still names callMainAsync with defaults in play', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock);
  tinyc.registerIncludeDir('/deps/include');
  assert.throws(
    () => tinyc.callMain(['https://example.com/a.c']),
    /callMain does not fetch URLs.*use callMainAsync/);
  assert.equal(callsNamed(mock, 'tinyc_main').length, 0);
  assert.equal(callsNamed(mock, 'main').length, 0);
});

test('callMain: non-runnable target gets no -nostdlib default', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock, { target: 'x86_64-linux-gnu' });
  const rc = tinyc.callMain(['-c', 'a.c', '-o', 'a.o']);
  assert.equal(rc, 7);
  const entry = callsNamed(mock, 'tinyc_main')[0];
  assert.deepEqual(entry[2], [VIRTUAL_BIN_PATH, '-c', 'a.c', '-o', 'a.o']);
});

test('callMain -run: a program argument shaped like a default does not suppress it', async () => {
  const mock = makeMock({
    tinyc_main(argc, argv) {
      mock.calls.push(['tinyc_main', argc, argv]);
      return 0; // compilation succeeds
    },
  });
  const tinyc = await loadTinycWithNative(mock);
  tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_HELLO);
  const rc = tinyc.callMain(['-run', '/src/prog.c', '-nostdlib']);
  assert.equal(rc, 7); // the product's proc_exit(7)
  const entries = callsNamed(mock, 'tinyc_main');
  assert.equal(entries.length, 1); // exactly the compile invocation
  assert.deepEqual(entries[0][2],
    [VIRTUAL_BIN_PATH, '-nostdlib', '-o', DEFAULT_RUN_OUTPUT, '/src/prog.c']);
});

// ---------------------------------------------------------------------
// Missing exports on the fine-grained API
// ---------------------------------------------------------------------

test('missing tcc_* export throws TinycMissingExportError naming it', async () => {
  const mock = makeMock({ tcc_compile_string: undefined });
  const tinyc = await loadTinycWithNative(mock);
  const state = tinyc.createState();
  assert.throws(
    () => state.compileString('int x;'),
    (err) => err instanceof TinycMissingExportError &&
      err.exportName === 'tcc_compile_string' &&
      /tcc_compile_string/.test(err.message)
  );
  state.delete();
});

// ---------------------------------------------------------------------
// Sysroot manifest vs upstream sources
// ---------------------------------------------------------------------

test('sysroot manifest lists the real upstream include files', () => {
  // Manifest sources resolve through the envelope lookup order:
  // wasm-backend/include first, vendor-tinycc/include second, and
  // tcclib.h is vendor-tinycc/tcclib.h.  Every listed source must
  // name a real file under that order.
  const lookupDirs = [
    new URL('../../wasm-backend/include/', import.meta.url),
    new URL('../../vendor-tinycc/include/', import.meta.url),
  ];
  for (const entry of sysrootManifest.includeFiles) {
    if (entry.source === 'tcclib.h') {
      assert.ok(
        existsSync(new URL('../../vendor-tinycc/tcclib.h', import.meta.url)),
        entry.source);
      continue;
    }
    assert.ok(entry.source.startsWith('include/'), entry.source);
    const name = entry.source.slice('include/'.length);
    assert.ok(
      lookupDirs.some((dir) => existsSync(new URL(name, dir))),
      `${entry.source} does not resolve in the lookup order`);
  }
  const paths = sysrootManifest.includeFiles.map((e) => e.path);
  assert.ok(paths.includes('/sysroot/include/tcclib.h'));
  assert.ok(paths.every((p) => p.startsWith(sysrootManifest.includeDir + '/')));
});

// ---------------------------------------------------------------------
// Worker module surface (import must be side-effect free off-worker)
// ---------------------------------------------------------------------

test('worker module imports cleanly and exposes TinycWorker', () => {
  assert.equal(typeof TinycWorker, 'function');
});

// ---------------------------------------------------------------------
// Multi-target registry
// ---------------------------------------------------------------------

test('targets: registry lists the supported targets, wasm32-wasi is the default', () => {
  assert.equal(DEFAULT_TARGET, 'wasm32-wasi');
  assert.deepEqual([...SUPPORTED_TARGETS], [
    'wasm32-wasi',
    'x86_64-linux-gnu',
    'aarch64-linux-gnu',
    'riscv64-linux-gnu',
    'x86_64-windows',
    'aarch64-linux-android',
    'x86_64-linux-android',
    'arm64-apple-darwin',
    'x86_64-apple-darwin',
    'x86_64-none',
    'aarch64-none',
    'riscv64-none',
  ]);
  assert.equal(isRunnableTarget('wasm32-wasi'), true);
  for (const t of SUPPORTED_TARGETS.slice(1)) {
    assert.equal(isRunnableTarget(t), false, t);
  }
  assert.deepEqual(targetModuleFiles('aarch64-linux-gnu'), {
    envelopeFile: 'tcc-aarch64-linux-gnu.tinyc.js',
  });
});

test('targets: unknown target is rejected with the supported list', async () => {
  await assert.rejects(
    loadTinyc({ target: 'sparc-unknown' }),
    (err) => /unknown target "sparc-unknown"/.test(err.message) &&
      err.message.includes('wasm32-wasi')
  );
});

test('targets: two instances of different targets coexist, virtual FS isolated', async () => {
  const mockA = makeMock();
  const mockB = makeMock();
  const a = await loadTinycWithNative(mockA, { target: 'x86_64-linux-gnu' });
  const b = await loadTinycWithNative(mockB, { target: 'wasm32-wasi' });
  assert.equal(a.target, 'x86_64-linux-gnu');
  assert.equal(b.target, 'wasm32-wasi');
  assert.equal(a.canRun, false);
  assert.equal(b.canRun, true);

  a.addFileSync('/src/only-a.c', 'int only_a;\n');
  assert.ok(a.fs.hasFile('/src/only-a.c'));
  assert.equal(b.fs.hasFile('/src/only-a.c'), false);

  const stateA = a.createState();
  stateA.compileString('int from_a;');
  assert.equal(callsNamed(mockA, 'tcc_compile_string').length, 1);
  assert.equal(callsNamed(mockB, 'tcc_compile_string').length, 0);
  stateA.delete();

  const stateB = b.createState();
  stateB.compileString('int from_b;');
  assert.equal(callsNamed(mockB, 'tcc_compile_string').length, 1);
  stateB.delete();
});

test('targets: module files load lazily, per target, at most once', async () => {
  clearTargetModuleCache();
  const loads = [];
  const loadModule = async (target, files) => {
    loads.push([target, files.envelopeFile]);
    return hookEnvelope(target, makeMock(), `__LAZY_MOCK_${target}`);
  };
  const one = await loadTinyc({ target: 'x86_64-windows', loadModule });
  assert.equal(one.target, 'x86_64-windows');
  assert.deepEqual(loads, [[
    'x86_64-windows', 'tcc-x86_64-windows.tinyc.js',
  ]]);
  // Same target again: served from the per-target cache, no reload.
  await loadTinyc({ target: 'x86_64-windows', loadModule });
  assert.equal(loads.length, 1);
  // A different target loads only its own module file.
  await loadTinyc({ target: 'riscv64-linux-gnu', loadModule });
  assert.deepEqual(loads.map((l) => l[0]), ['x86_64-windows', 'riscv64-linux-gnu']);
  assert.deepEqual(getLoadedTargets().sort(), ['riscv64-linux-gnu', 'x86_64-windows']);
  delete globalThis['__LAZY_MOCK_x86_64-windows'];
  delete globalThis['__LAZY_MOCK_riscv64-linux-gnu'];
  clearTargetModuleCache();
});

// ---------------------------------------------------------------------
// Hand-assembled wasm modules for the run tests (no wasm toolchain
// in this environment; each array is the byte encoding of the WAT
// described above it, validated with WebAssembly.validate).
// ---------------------------------------------------------------------

// (module (func (export "add") (param i32 i32) (result i32)
//   local.get 0 local.get 1 i32.add))
const WASM_ADD = new Uint8Array([
  0x00,0x61,0x73,0x6d, 0x01,0x00,0x00,0x00,
  0x01,0x07,0x01, 0x60,0x02,0x7f,0x7f,0x01,0x7f,
  0x03,0x02,0x01,0x00,
  0x07,0x07,0x01, 0x03,0x61,0x64,0x64, 0x00,0x00,
  0x0a,0x09,0x01, 0x07,0x00, 0x20,0x00,0x20,0x01,0x6a,0x0b,
]);

// (module (func (export "main") (param i32 i32) (result i32)
//   i32.const 42))
// A standalone main product: exports main, no _start — the shape
// the wasm32 backend's EXE output takes for a hosted program.
const WASM_MAIN = new Uint8Array([
  0x00,0x61,0x73,0x6d, 0x01,0x00,0x00,0x00,
  0x01,0x07,0x01, 0x60,0x02,0x7f,0x7f,0x01,0x7f,
  0x03,0x02,0x01,0x00,
  0x07,0x08,0x01, 0x04,0x6d,0x61,0x69,0x6e, 0x00,0x00,
  0x0a,0x06,0x01, 0x04,0x00, 0x41,0x2a,0x0b,
]);

// (module (func (export "main") (param i32 i32) (result i32)
//   local.get 0 local.get 1 i32.add i32.const 42 i32.add))
// A standalone main product whose result exposes the arguments it
// was called with: entered as main(0, 0) it returns 42, entered
// with callArgs [19, 23] it returns 84.
const WASM_MAIN_ARGS = new Uint8Array([
  0x00,0x61,0x73,0x6d, 0x01,0x00,0x00,0x00,
  0x01,0x07,0x01, 0x60,0x02,0x7f,0x7f,0x01,0x7f,
  0x03,0x02,0x01,0x00,
  0x07,0x08,0x01, 0x04,0x6d,0x61,0x69,0x6e, 0x00,0x00,
  0x0a,0x0c,0x01, 0x0a,0x00, 0x20,0x00,0x20,0x01,0x6a,0x41,0x2a,0x6a,0x0b,
]);

const WASI_NAME = [0x77,0x61,0x73,0x69,0x5f,0x73,0x6e,0x61,0x70,0x73,0x68,0x6f,0x74,0x5f,0x70,0x72,0x65,0x76,0x69,0x65,0x77,0x31]; // "wasi_snapshot_preview1"

// (module
//   (import "wasi_snapshot_preview1" "fd_write" (func (param i32 i32 i32 i32) (result i32)))
//   (import "wasi_snapshot_preview1" "proc_exit" (func (param i32)))
//   (memory (export "memory") 1)
//   (func (export "_start")
//     ;; iovec at 0 = { ptr: 1024, len: 16 }; fd_write(1, 0, 1, 8); proc_exit(7)
//     ...)
//   (data (i32.const 1024) "hello from wasm\n"))
const WASM_HELLO = new Uint8Array([
  0x00,0x61,0x73,0x6d, 0x01,0x00,0x00,0x00,
  0x01,0x10,0x03, 0x60,0x04,0x7f,0x7f,0x7f,0x7f,0x01,0x7f, 0x60,0x01,0x7f,0x00, 0x60,0x00,0x00,
  0x02,0x46,0x02,
    0x16,...WASI_NAME, 0x08,0x66,0x64,0x5f,0x77,0x72,0x69,0x74,0x65, 0x00,0x00,
    0x16,...WASI_NAME, 0x09,0x70,0x72,0x6f,0x63,0x5f,0x65,0x78,0x69,0x74, 0x00,0x01,
  0x03,0x02,0x01,0x02,
  0x05,0x03,0x01,0x00,0x01,
  0x07,0x13,0x02, 0x06,0x6d,0x65,0x6d,0x6f,0x72,0x79,0x02,0x00, 0x06,0x5f,0x73,0x74,0x61,0x72,0x74,0x00,0x02,
  0x0a,0x22,0x01,0x20,
    0x00,
    0x41,0x00, 0x41,0x80,0x08, 0x36,0x02,0x00,
    0x41,0x04, 0x41,0x10, 0x36,0x02,0x00,
    0x41,0x01, 0x41,0x00, 0x41,0x01, 0x41,0x08, 0x10,0x00, 0x1a,
    0x41,0x07, 0x10,0x01,
    0x0b,
  0x0b,0x17,0x01, 0x00, 0x41,0x80,0x08,0x0b, 0x10,
    0x68,0x65,0x6c,0x6c,0x6f,0x20,0x66,0x72,0x6f,0x6d,0x20,0x77,0x61,0x73,0x6d,0x0a,
]);

// (module
//   (import "wasi_snapshot_preview1" "args_sizes_get" (func (param i32 i32) (result i32)))
//   (import "wasi_snapshot_preview1" "proc_exit" (func (param i32)))
//   (memory (export "memory") 1)
//   (func (export "_start")
//     ;; args_sizes_get(0, 4); proc_exit(mem[0])  -- exits with argc
//     ...))
const WASM_ARGC = new Uint8Array([
  0x00,0x61,0x73,0x6d, 0x01,0x00,0x00,0x00,
  0x01,0x0e,0x03, 0x60,0x02,0x7f,0x7f,0x01,0x7f, 0x60,0x01,0x7f,0x00, 0x60,0x00,0x00,
  0x02,0x4c,0x02,
    0x16,...WASI_NAME, 0x0e,0x61,0x72,0x67,0x73,0x5f,0x73,0x69,0x7a,0x65,0x73,0x5f,0x67,0x65,0x74, 0x00,0x00,
    0x16,...WASI_NAME, 0x09,0x70,0x72,0x6f,0x63,0x5f,0x65,0x78,0x69,0x74, 0x00,0x01,
  0x03,0x02,0x01,0x02,
  0x05,0x03,0x01,0x00,0x01,
  0x07,0x13,0x02, 0x06,0x6d,0x65,0x6d,0x6f,0x72,0x79,0x02,0x00, 0x06,0x5f,0x73,0x74,0x61,0x72,0x74,0x00,0x02,
  0x0a,0x12,0x01,0x10,
    0x00,
    0x41,0x00, 0x41,0x04, 0x10,0x00, 0x1a,
    0x41,0x00, 0x28,0x02,0x00, 0x10,0x01,
    0x0b,
]);

// (module
//   (import "env" "printf" (func (param i32 i32) (result i32)))
//   (import "env" "memcpy" (func (param i32 i32 i32) (result i32)))
//   (import "env" "malloc" (func (param i32) (result i32)))
//   (import "env" "free" (func (param i32)))
//   (memory (export "memory") 2)
//   (func (export "_start")
//     ;; buf = malloc(32); buf = "ABCDEFGH"; dest = malloc(32);
//     ;; memcpy(dest, buf, 9); free(buf); buf2 = malloc(32);
//     ;; printf("val=%d str=%s\n", 42, "hi");
//     ;; printf("copy=%s reuse=%d\n", dest, buf2 == buf)
//     ...)
//   (data (i32.const 1024) "val=%d str=%s\n\00")
//   (data (i32.const 2048) "hi\00")
//   (data (i32.const 3072) "copy=%s reuse=%d\n\00"))
const WASM_SHIMTEST = new Uint8Array([
  0x00,0x61,0x73,0x6d,0x01,0x00,0x00,0x00,0x01,0x1a,0x05,0x60,
  0x02,0x7f,0x7f,0x01,0x7f,0x60,0x03,0x7f,0x7f,0x7f,0x01,0x7f,
  0x60,0x01,0x7f,0x01,0x7f,0x60,0x01,0x7f,0x00,0x60,0x00,0x00,
  0x02,0x33,0x04,0x03,0x65,0x6e,0x76,0x06,0x70,0x72,0x69,0x6e,
  0x74,0x66,0x00,0x00,0x03,0x65,0x6e,0x76,0x06,0x6d,0x65,0x6d,
  0x63,0x70,0x79,0x00,0x01,0x03,0x65,0x6e,0x76,0x06,0x6d,0x61,
  0x6c,0x6c,0x6f,0x63,0x00,0x02,0x03,0x65,0x6e,0x76,0x04,0x66,
  0x72,0x65,0x65,0x00,0x03,0x03,0x02,0x01,0x04,0x05,0x03,0x01,
  0x00,0x02,0x07,0x13,0x02,0x06,0x6d,0x65,0x6d,0x6f,0x72,0x79,
  0x02,0x00,0x06,0x5f,0x73,0x74,0x61,0x72,0x74,0x00,0x04,0x0a,
  0xb9,0x01,0x01,0xb6,0x01,0x00,0x41,0x80,0x20,0x41,0x20,0x10,
  0x02,0x36,0x02,0x00,0x41,0x80,0x20,0x28,0x02,0x00,0x41,0xc1,
  0x84,0x8d,0xa2,0x04,0x36,0x02,0x00,0x41,0x80,0x20,0x28,0x02,
  0x00,0x41,0xc5,0x8c,0x9d,0xc2,0x04,0x36,0x02,0x04,0x41,0x80,
  0x20,0x28,0x02,0x00,0x41,0x00,0x36,0x02,0x08,0x41,0x84,0x20,
  0x41,0x20,0x10,0x02,0x36,0x02,0x00,0x41,0x84,0x20,0x28,0x02,
  0x00,0x41,0x80,0x20,0x28,0x02,0x00,0x41,0x09,0x10,0x01,0x1a,
  0x41,0x80,0x20,0x28,0x02,0x00,0x10,0x03,0x41,0x88,0x20,0x41,
  0x20,0x10,0x02,0x36,0x02,0x00,0x41,0x8c,0x20,0x41,0x88,0x20,
  0x28,0x02,0x00,0x41,0x80,0x20,0x28,0x02,0x00,0x46,0x36,0x02,
  0x00,0x41,0x80,0xc0,0x00,0x41,0x2a,0x36,0x02,0x00,0x41,0x84,
  0xc0,0x00,0x41,0x80,0x10,0x36,0x02,0x00,0x41,0x80,0x08,0x41,
  0x80,0xc0,0x00,0x10,0x00,0x1a,0x41,0x90,0xc0,0x00,0x41,0x84,
  0x20,0x28,0x02,0x00,0x36,0x02,0x00,0x41,0x94,0xc0,0x00,0x41,
  0x8c,0x20,0x28,0x02,0x00,0x36,0x02,0x00,0x41,0x80,0x18,0x41,
  0x90,0xc0,0x00,0x10,0x00,0x1a,0x0b,0x0b,0x37,0x03,0x00,0x41,
  0x80,0x08,0x0b,0x0f,0x76,0x61,0x6c,0x3d,0x25,0x64,0x20,0x73,
  0x74,0x72,0x3d,0x25,0x73,0x0a,0x00,0x00,0x41,0x80,0x10,0x0b,
  0x03,0x68,0x69,0x00,0x00,0x41,0x80,0x18,0x0b,0x12,0x63,0x6f,
  0x70,0x79,0x3d,0x25,0x73,0x20,0x72,0x65,0x75,0x73,0x65,0x3d,
  0x25,0x64,0x0a,0x00,
]);

// (module
//   (import "env" "my_custom_add" (func (param i32 i32) (result i32)))
//   (import "env" "host_log" (func (param i32)))
//   (memory (export "memory") 1)
//   (func (export "run") (result i32)
//     (call 1 (i32.const 1024))          ;; host_log("custom says hi")
//     (call 0 (i32.const 19) (i32.const 23)))
//   (data (i32.const 1024) "custom says hi\00"))
// Neither import is a default shim: this module drives the
// missing-import diagnostic and the shim registration tests.
const WASM_CUSTOM = new Uint8Array([
  0x00,0x61,0x73,0x6d,0x01,0x00,0x00,0x00,0x01,0x0f,0x03,0x60,
  0x02,0x7f,0x7f,0x01,0x7f,0x60,0x01,0x7f,0x00,0x60,0x00,0x01,
  0x7f,0x02,0x24,0x02,0x03,0x65,0x6e,0x76,0x0d,0x6d,0x79,0x5f,
  0x63,0x75,0x73,0x74,0x6f,0x6d,0x5f,0x61,0x64,0x64,0x00,0x00,
  0x03,0x65,0x6e,0x76,0x08,0x68,0x6f,0x73,0x74,0x5f,0x6c,0x6f,
  0x67,0x00,0x01,0x03,0x02,0x01,0x02,0x05,0x03,0x01,0x00,0x01,
  0x07,0x10,0x02,0x06,0x6d,0x65,0x6d,0x6f,0x72,0x79,0x02,0x00,
  0x03,0x72,0x75,0x6e,0x00,0x02,0x0a,0x0f,0x01,0x0d,0x00,0x41,
  0x80,0x08,0x10,0x01,0x41,0x13,0x41,0x17,0x10,0x00,0x0b,0x0b,
  0x16,0x01,0x00,0x41,0x80,0x08,0x0b,0x0f,0x63,0x75,0x73,0x74,
  0x6f,0x6d,0x20,0x73,0x61,0x79,0x73,0x20,0x68,0x69,0x00,
]);

// (module
//   (import "env" "host_fill" (func (param i32) (result i32)))
//   (import "env" "host_log" (func (param i32)))
//   (memory (export "memory") 1)
//   (func (export "run") (result i32) (local $n i32)
//     (local.set $n (call 0 (i32.const 1024)))  ;; host_fill(buf)
//     (call 1 (i32.const 1024))                 ;; host_log(buf)
//     (local.get $n)))
const WASM_WRITE = new Uint8Array([
  0x00,0x61,0x73,0x6d,0x01,0x00,0x00,0x00,0x01,0x0e,0x03,0x60,
  0x01,0x7f,0x01,0x7f,0x60,0x01,0x7f,0x00,0x60,0x00,0x01,0x7f,
  0x02,0x20,0x02,0x03,0x65,0x6e,0x76,0x09,0x68,0x6f,0x73,0x74,
  0x5f,0x66,0x69,0x6c,0x6c,0x00,0x00,0x03,0x65,0x6e,0x76,0x08,
  0x68,0x6f,0x73,0x74,0x5f,0x6c,0x6f,0x67,0x00,0x01,0x03,0x02,
  0x01,0x02,0x05,0x03,0x01,0x00,0x01,0x07,0x10,0x02,0x06,0x6d,
  0x65,0x6d,0x6f,0x72,0x79,0x02,0x00,0x03,0x72,0x75,0x6e,0x00,
  0x02,0x0a,0x14,0x01,0x12,0x01,0x01,0x7f,0x41,0x80,0x08,0x10,
  0x00,0x21,0x00,0x41,0x80,0x08,0x10,0x01,0x20,0x00,0x0b,
]);

// (module
//   (import "env" "my_custom_add" (func (param i32 i32) (result i32)))
//   (import "wasi_snapshot_preview1" "proc_exit" (func (param i32)))
//   (memory (export "memory") 1)
//   (func (export "_start")
//     (call 1 (call 0 (i32.const 19) (i32.const 23)))))  ;; proc_exit(add(19,23))
const WASM_CUSTOM_START = new Uint8Array([
  0x00,0x61,0x73,0x6d,0x01,0x00,0x00,0x00,0x01,0x0e,0x03,0x60,
  0x02,0x7f,0x7f,0x01,0x7f,0x60,0x01,0x7f,0x00,0x60,0x00,0x00,
  0x02,0x38,0x02,0x03,0x65,0x6e,0x76,0x0d,0x6d,0x79,0x5f,0x63,
  0x75,0x73,0x74,0x6f,0x6d,0x5f,0x61,0x64,0x64,0x00,0x00,0x16,
  0x77,0x61,0x73,0x69,0x5f,0x73,0x6e,0x61,0x70,0x73,0x68,0x6f,
  0x74,0x5f,0x70,0x72,0x65,0x76,0x69,0x65,0x77,0x31,0x09,0x70,
  0x72,0x6f,0x63,0x5f,0x65,0x78,0x69,0x74,0x00,0x01,0x03,0x02,
  0x01,0x02,0x05,0x03,0x01,0x00,0x01,0x07,0x13,0x02,0x06,0x6d,
  0x65,0x6d,0x6f,0x72,0x79,0x02,0x00,0x06,0x5f,0x73,0x74,0x61,
  0x72,0x74,0x00,0x02,0x0a,0x0c,0x01,0x0a,0x00,0x41,0x13,0x41,
  0x17,0x10,0x00,0x10,0x01,0x0b,
]);

// ---------------------------------------------------------------------
// Run guard: only the wasm32 target runs in the browser
// ---------------------------------------------------------------------

test('run guard: non-wasm target rejects -run in callMain before reaching native', async () => {
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock, { target: 'aarch64-linux-gnu' });
  assert.throws(
    () => tinyc.callMain(['-run', '/src/a.c']),
    (err) => err instanceof TinycRunNotSupportedError &&
      err.target === 'aarch64-linux-gnu' &&
      /cannot be run in the browser/.test(err.message) &&
      /only be compiled to a file/.test(err.message)
  );
  // The guard fired in the glue layer: native main was never called.
  assert.equal(callsNamed(mock, 'tinyc_main').length, 0);
  assert.equal(callsNamed(mock, 'main').length, 0);
  // Compiling to a file on the same target is not affected.
  const rc = tinyc.callMain(['-c', '/src/a.c', '-o', '/out/a.o']);
  assert.equal(rc, 7);
  assert.equal(callsNamed(mock, 'tinyc_main').length, 1);
});

test('run guard: darwin target rejects -run and state.run before reaching native', async () => {
  const runCalls = [];
  const mock = makeMock({
    tcc_run(h, argc, argv) { runCalls.push([h, argc, argv]); return 42; },
  });
  const tinyc = await loadTinycWithNative(mock, { target: 'arm64-apple-darwin' });
  assert.equal(tinyc.canRun, false);
  assert.throws(
    () => tinyc.callMain(['-run', '/src/a.c']),
    (err) => err instanceof TinycRunNotSupportedError &&
      err.target === 'arm64-apple-darwin' &&
      /cannot be run in the browser/.test(err.message)
  );
  const state = tinyc.createState();
  assert.throws(
    () => state.run([]),
    (err) => err instanceof TinycRunNotSupportedError && err.target === 'arm64-apple-darwin'
  );
  // Neither path reached the native module.
  assert.equal(callsNamed(mock, 'tinyc_main').length, 0);
  assert.equal(callsNamed(mock, 'main').length, 0);
  assert.equal(runCalls.length, 0);
  state.delete();
});

test('run guard: non-wasm target rejects state.run even when tcc_run exists', async () => {
  const runCalls = [];
  const mock = makeMock({
    tcc_run(h, argc, argv) { runCalls.push([h, argc, argv]); return 42; },
  });
  const tinyc = await loadTinycWithNative(mock, { target: 'riscv64-linux-gnu' });
  const state = tinyc.createState();
  assert.throws(
    () => state.run([]),
    (err) => err instanceof TinycRunNotSupportedError && err.target === 'riscv64-linux-gnu'
  );
  assert.equal(runCalls.length, 0);
  state.delete();
});

test('run: wasm32 target state.run compiles to a file and instantiates it in the host', async () => {
  const runCalls = [];
  const mock = makeMock({
    tcc_run(h, argc, argv) { runCalls.push([h, argc, argv]); return 42; },
  });
  const outChunks = [];
  const tinyc = await loadTinycWithNative(mock, {
    io: { out: (t) => outChunks.push(t), err: () => {} },
  });
  assert.equal(tinyc.target, 'wasm32-wasi');
  // The mock "compiler" produces its product by having the bytes
  // ready in the virtual FS at the default run output path.
  tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_HELLO);
  const state = tinyc.createState();
  const rc = state.run([]);
  assert.equal(rc, 7); // the product's proc_exit(7), not tcc_run's 42
  assert.equal(runCalls.length, 0); // tcc_run is never used
  const outputs = callsNamed(mock, 'tcc_output_file');
  assert.equal(outputs.length, 1);
  assert.equal(outputs[0][2], DEFAULT_RUN_OUTPUT);
  assert.equal(outChunks.join(''), 'hello from wasm\n');
  state.delete();
});

test('run: wasm32 target callMain -run compiles then instantiates; native main never sees -run', async () => {
  const mock = makeMock({
    tinyc_main(argc, argv) {
      mock.calls.push(['tinyc_main', argc, argv]);
      return 0; // compilation succeeds
    },
  });
  const outChunks = [];
  const tinyc = await loadTinycWithNative(mock, {
    io: { out: (t) => outChunks.push(t), err: () => {} },
  });
  tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_HELLO);
  const rc = tinyc.callMain(['-run', '/src/prog.c', 'x']);
  assert.equal(rc, 7); // the product's proc_exit(7)
  const entries = callsNamed(mock, 'tinyc_main');
  assert.equal(entries.length, 1); // exactly the compile invocation
  assert.deepEqual(entries[0][2], [VIRTUAL_BIN_PATH, '-nostdlib', '-o', DEFAULT_RUN_OUTPUT, '/src/prog.c']);
  assert.ok(!entries[0][2].includes('-run'));
  assert.equal(outChunks.join(''), 'hello from wasm\n');
});

test('run: wasm32 target callMain -run enters a standalone main product at main(0, 0)', async () => {
  const mock = makeMock({
    tinyc_main(argc, argv) {
      mock.calls.push(['tinyc_main', argc, argv]);
      return 0; // compilation succeeds
    },
  });
  const tinyc = await loadTinycWithNative(mock);
  // The "compiler" leaves a standalone main product (exports
  // main, no _start) at the default run output path.
  tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_MAIN);
  const rc = tinyc.callMain(['-run', '/src/prog.c']);
  assert.equal(rc, 42); // main(0, 0)'s return value
});

test('runWasmFile: executes a product stored in the virtual FS without recompiling', async () => {
  const mock = makeMock({});
  const outChunks = [];
  const tinyc = await loadTinycWithNative(mock, {
    io: { out: (t) => outChunks.push(t), err: () => {} },
  });
  tinyc.addFileSync('/out/prog.wasm', WASM_HELLO);
  const rc = tinyc.runWasmFile('/out/prog.wasm');
  assert.equal(rc, 7); // the product's proc_exit(7)
  assert.equal(outChunks.join(''), 'hello from wasm\n');
  assert.equal(callsNamed(mock, 'tinyc_main').length, 0); // nothing recompiled
});

test('runWasmFile: function-style entry and instance shims apply, same stack as -run', async () => {
  const mock = makeMock({});
  const tinyc = await loadTinycWithNative(mock);
  tinyc.addFileSync('/out/add.wasm', WASM_ADD);
  assert.equal(tinyc.runWasmFile('/out/add.wasm', { entry: 'add', callArgs: [19, 23] }), 42);
  // WASM_CUSTOM imports env.my_custom_add and env.host_log; the
  // instance-level shims must satisfy them here exactly as they do
  // on the state.run / "-run" paths.
  tinyc.addFileSync('/out/custom.wasm', WASM_CUSTOM);
  const seen = [];
  tinyc.registerShim('my_custom_add', (ctx, a, b) => { seen.push([a, b]); return a + b; });
  tinyc.registerShims({ host_log: (ctx, ptr) => { ctx.readCString(ptr); } });
  const rc = tinyc.runWasmFile('/out/custom.wasm', { entry: 'run' });
  assert.deepEqual(seen, [[19, 23]]);
  assert.equal(rc, 42);
});

test('runWasmFile: a standalone main product runs at main(0, 0) with no explicit entry', async () => {
  const tinyc = await loadTinycWithNative(makeMock({}));
  tinyc.addFileSync('/out/main.wasm', WASM_MAIN);
  assert.equal(tinyc.runWasmFile('/out/main.wasm'), 42); // main(0, 0)'s return value
  // The arguments are observable in this fixture's result: only a
  // main(0, 0) entry returns 42 here.
  tinyc.addFileSync('/out/main-args.wasm', WASM_MAIN_ARGS);
  assert.equal(tinyc.runWasmFile('/out/main-args.wasm'), 42);
});

test('runWasmFile: an explicit entry and callArgs on a main product pass through unchanged', async () => {
  const tinyc = await loadTinycWithNative(makeMock({}));
  tinyc.addFileSync('/out/main-args.wasm', WASM_MAIN_ARGS);
  assert.equal(
    tinyc.runWasmFile('/out/main-args.wasm', { entry: 'main', callArgs: [19, 23] }), 84);
});

test('runWasmFile: a module exporting neither _start nor main keeps the no-_start error', async () => {
  const tinyc = await loadTinycWithNative(makeMock({}));
  tinyc.addFileSync('/out/add.wasm', WASM_ADD);
  assert.throws(() => tinyc.runWasmFile('/out/add.wasm'), /exports no _start/);
});

test('runWasmFile: unsatisfiable imports throw TinycMissingImportError naming every missing import', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  tinyc.addFileSync('/out/custom.wasm', WASM_CUSTOM);
  let caught;
  try {
    tinyc.runWasmFile('/out/custom.wasm', { entry: 'run' });
  } catch (err) {
    caught = err;
  }
  assert.ok(caught instanceof TinycMissingImportError);
  assert.deepEqual(caught.missing, ['env.my_custom_add', 'env.host_log']);
  assert.match(caught.message, /env\.my_custom_add, env\.host_log/);
});

// ---------------------------------------------------------------------
// runWasmModule: real modules executed by the host
// ---------------------------------------------------------------------

test('runWasmModule: function-style entry returns the export result (async and sync)', async () => {
  assert.equal(await runWasmModule(WASM_ADD, { entry: 'add', args: [19, 23] }), 42);
  assert.equal(runWasmModuleSync(WASM_ADD, { entry: 'add', args: [19, 23] }), 42);
  assert.equal(runWasmModuleSync(WASM_ADD, { entry: 'add', callArgs: [1, 2] }), 3);
});

test('runWasmModule: _start writes through the WASI fd_write shim; proc_exit becomes the exit code', async () => {
  for (const run of [(b, o) => runWasmModuleSync(b, o), (b, o) => runWasmModule(b, o)]) {
    const dec = new TextDecoder();
    let text = '';
    const io = {
      out: (b) => { text += dec.decode(b, { stream: true }); },
      err: (b) => { text += dec.decode(b, { stream: true }); },
    };
    const result = await run(WASM_HELLO, { io });
    assert.deepEqual(result, { exitCode: 7 }); // the module's proc_exit(7)
    assert.equal(text, 'hello from wasm\n');
  }
});

test('runWasmModule: the args shim feeds _start the WASI argv', () => {
  assert.deepEqual(runWasmModuleSync(WASM_ARGC, { args: ['prog', 'a', 'b'] }), { exitCode: 3 });
  assert.deepEqual(runWasmModuleSync(WASM_ARGC, { args: ['prog'] }), { exitCode: 1 });
});

test('memory helpers: writeModuleData/readModuleData/readModuleCString at a caller offset', () => {
  const instance = new WebAssembly.Instance(new WebAssembly.Module(WASM_HELLO), {
    wasi_snapshot_preview1: { fd_write: () => 0, proc_exit: () => {} },
  });
  const { ptr, length } = writeModuleData(instance, 'tinyc', { offset: 2048 });
  assert.equal(ptr, 2048);
  assert.equal(length, 5);
  assert.equal(new TextDecoder().decode(readModuleData(instance, ptr, length)), 'tinyc');
  writeModuleData(instance, new Uint8Array([0x68, 0x69, 0x00]), { offset: 4096 });
  assert.equal(readModuleCString(instance, 4096), 'hi');
  // This module exports no malloc, and no offset was given: refuse.
  assert.throws(() => writeModuleData(instance, 'x'), /exported malloc or options\.offset/);
});

// ---------------------------------------------------------------------
// Default libc shims (runtime-shims.mjs)
// ---------------------------------------------------------------------

test('default shims: printf formats into io, memcpy copies, malloc/free reuse the heap', () => {
  const dec = new TextDecoder();
  let text = '';
  const io = {
    out: (b) => { text += dec.decode(b, { stream: true }); },
    err: (b) => { text += dec.decode(b, { stream: true }); },
  };
  const result = runWasmModuleSync(WASM_SHIMTEST, { io });
  assert.deepEqual(result, { exitCode: 0 });
  // "copy=ABCDEFGH" proves memcpy; "reuse=1" proves the block freed
  // by free(buf) was handed out again by the next malloc(32).
  assert.equal(text, 'val=42 str=hi\ncopy=ABCDEFGH reuse=1\n');
});

test('default shims: a same-named options.imports entry replaces the default shim', () => {
  const dec = new TextDecoder();
  let text = '';
  const io = {
    out: (b) => { text += dec.decode(b, { stream: true }); },
    err: () => {},
  };
  const result = runWasmModuleSync(WASM_SHIMTEST, {
    io,
    imports: { env: { printf: () => 0 } },
  });
  assert.deepEqual(result, { exitCode: 0 }); // memcpy/malloc/free still ran
  assert.equal(text, ''); // both printf calls went to the replacement
});

// ---------------------------------------------------------------------
// Custom shim registration and the missing-import diagnostic
// ---------------------------------------------------------------------

test('custom shims: unsatisfiable imports throw TinycMissingImportError naming every missing import', async () => {
  let caught;
  try {
    runWasmModuleSync(WASM_CUSTOM, { entry: 'run' });
  } catch (err) {
    caught = err;
  }
  assert.ok(caught instanceof TinycMissingImportError);
  assert.deepEqual(caught.missing, ['env.my_custom_add', 'env.host_log']);
  assert.match(caught.message, /env\.my_custom_add, env\.host_log/);
  assert.match(caught.message, /registerShim/);
  await assert.rejects(
    runWasmModule(WASM_CUSTOM, { entry: 'run' }),
    (err) => err instanceof TinycMissingImportError
  );
});

test('custom shims: instance-level registration serves state.run; ctx reads module memory', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_CUSTOM);
  const seen = [];
  const logs = [];
  tinyc.registerShim('my_custom_add', (ctx, a, b) => { seen.push([a, b]); return a + b; });
  tinyc.registerShims({ host_log: (ctx, ptr) => { logs.push(ctx.readCString(ptr)); } });
  const state = tinyc.createState();
  const rc = state.run([], { entry: 'run' });
  assert.equal(rc, 42);
  assert.deepEqual(seen, [[19, 23]]); // the C arguments arrived as numbers
  assert.deepEqual(logs, ['custom says hi']); // read from the module's memory via ctx
  state.delete();
});

test('custom shims: ctx.writeCString writes a NUL-terminated string read back via ctx.readCString', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_WRITE);
  const logs = [];
  let written = -1;
  tinyc.registerShim('host_fill', (ctx, ptr) => {
    written = ctx.writeCString(ptr, 'filled by shim');
    return written;
  });
  tinyc.registerShim('host_log', (ctx, ptr) => { logs.push(ctx.readCString(ptr)); });
  const state = tinyc.createState();
  const rc = state.run([], { entry: 'run' });
  assert.equal(rc, 15); // 'filled by shim' is 14 chars + the NUL terminator
  assert.equal(written, 15);
  assert.deepEqual(logs, ['filled by shim']); // the module's buffer now holds the string
  state.delete();
});

test('custom shims: per-run shims override instance registrations for that run only', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_CUSTOM);
  tinyc.registerShim('my_custom_add', (ctx, a, b) => a + b);
  tinyc.registerShim('host_log', () => {});
  const state = tinyc.createState();
  assert.equal(state.run([], { entry: 'run' }), 42);
  assert.equal(state.run([], { entry: 'run', shims: { my_custom_add: () => 7 } }), 7);
  // The per-run override does not disturb the instance registration.
  assert.equal(state.run([], { entry: 'run' }), 42);
  state.delete();
});

test('custom shims: unregisterShim removes an instance registration', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_CUSTOM);
  tinyc.registerShims({
    my_custom_add: (ctx, a, b) => a + b,
    host_log: () => {},
  });
  const state = tinyc.createState();
  assert.equal(state.run([], { entry: 'run' }), 42);
  tinyc.unregisterShim('my_custom_add');
  assert.throws(
    () => state.run([], { entry: 'run' }),
    (err) => err instanceof TinycMissingImportError &&
      err.missing.includes('env.my_custom_add') &&
      !err.missing.includes('env.host_log')
  );
  state.delete();
});

test('custom shims: callMain -run forwards per-run shims to the execution', async () => {
  const mock = makeMock({
    tinyc_main(argc, argv) {
      mock.calls.push(['tinyc_main', argc, argv]);
      return 0; // compilation succeeds
    },
  });
  const tinyc = await loadTinycWithNative(mock);
  tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_CUSTOM_START);
  // Without the shim, the missing-import diagnostic fires.
  assert.throws(
    () => tinyc.callMain(['-run', '/src/p.c']),
    (err) => err instanceof TinycMissingImportError &&
      err.missing.includes('env.my_custom_add')
  );
  const rc = tinyc.callMain(['-run', '/src/p.c'], {
    shims: { my_custom_add: (ctx, a, b) => a + b },
  });
  assert.equal(rc, 42); // proc_exit(my_custom_add(19, 23))
});

test('custom shims: package-global registration serves new instances and bare runWasmModule calls', async () => {
  registerGlobalShims({
    my_custom_add: (ctx, a, b) => a + b,
    host_log: () => {},
  });
  try {
    assert.equal(runWasmModuleSync(WASM_CUSTOM, { entry: 'run' }), 42);
    const tinyc = await loadTinycWithNative(makeMock());
    tinyc.addFileSync(DEFAULT_RUN_OUTPUT, WASM_CUSTOM);
    const state = tinyc.createState();
    assert.equal(state.run([], { entry: 'run' }), 42);
    state.delete();
  } finally {
    unregisterGlobalShim('my_custom_add');
    unregisterGlobalShim('host_log');
  }
  // After unregistering, the diagnostic is back.
  assert.throws(
    () => runWasmModuleSync(WASM_CUSTOM, { entry: 'run' }),
    TinycMissingImportError
  );
});

test('worker: TinycWorker.registerShim throws and points at the shimModules option', () => {
  const worker = Object.create(TinycWorker.prototype);
  assert.throws(() => worker.registerShim('x', () => {}), /postMessage/);
  assert.throws(() => worker.registerShim('x', () => {}), /shimModules/);
  assert.throws(() => worker.registerShims({}), /shimModules/);
});

// ---------------------------------------------------------------------
// TinycWorker protocol: fsBackend readback, option validation, the
// VFS / export / state RPC surface. Node has no browser Worker, so
// a scripted fake stands in for the worker thread: it records the
// requests and answers from a per-test script. The worker-side
// handlers themselves run in the Chromium consumer suite.
// ---------------------------------------------------------------------

class FakeWorkerEnd {
  constructor(script) {
    this.script = script;
    this.sent = [];
    this._listeners = new Map();
    this.terminated = false;
  }

  addEventListener(type, fn) {
    if (!this._listeners.has(type)) this._listeners.set(type, []);
    this._listeners.get(type).push(fn);
  }

  postMessage(msg) {
    this.sent.push(msg);
    queueMicrotask(async () => {
      try {
        const result = await this.script(msg.type, msg.payload, msg);
        this._emit('message', { data: { id: msg.id, ok: true, result } });
      } catch (err) {
        this._emit('message', {
          data: {
            id: msg.id, ok: false,
            error: { name: err?.name ?? 'Error', message: err?.message ?? String(err) },
          },
        });
      }
    });
  }

  _emit(type, ev) {
    for (const fn of this._listeners.get(type) ?? []) fn(ev);
  }

  terminate() {
    this.terminated = true;
  }
}

async function withFakeWorker(script, fn) {
  const had = 'Worker' in globalThis;
  const saved = globalThis.Worker;
  const ends = [];
  globalThis.Worker = class {
    constructor(url, opts) {
      const end = new FakeWorkerEnd(script);
      end.url = url;
      end.opts = opts;
      ends.push(end);
      return end;
    }
  };
  try {
    return await fn(ends);
  } finally {
    if (had) globalThis.Worker = saved;
    else delete globalThis.Worker;
  }
}

const FAKE_INFO = {
  ready: true, fsBackend: 'opfs', target: 'wasm32-wasi',
  canRun: true, nativeMode: 'emscripten',
};

test('worker: fsBackend is undefined before init and reads back the worker instance\'s actual backend', async () => {
  await withFakeWorker(async (type) => {
    if (type === 'init') return FAKE_INFO;
    throw new Error(`unexpected request: ${type}`);
  }, async (ends) => {
    const worker = new TinycWorker({
      target: 'wasm32-wasi', sysroot: true,
      baseUrl: 'https://example.test/pkg/', transport: 'fetch',
    });
    assert.equal(worker.fsBackend, undefined);
    const info = await worker.init();
    assert.deepEqual(info, FAKE_INFO);
    assert.equal(worker.fsBackend, 'opfs');
    // The init payload carries the data options through, baseUrl
    // and transport included.
    const initMsg = ends[0].sent.find((m) => m.type === 'init');
    assert.equal(initMsg.payload.target, 'wasm32-wasi');
    assert.equal(initMsg.payload.sysroot, true);
    assert.equal(initMsg.payload.baseUrl, 'https://example.test/pkg/');
    assert.equal(initMsg.payload.transport, 'fetch');
    // init is idempotent: no second request, same info.
    assert.equal(await worker.init(), info);
    assert.equal(ends[0].sent.filter((m) => m.type === 'init').length, 1);
    worker.terminate();
  });
});

test('worker: constructor rejects unpostable and unknown options by name', () => {
  // Validation precedes the Worker API check, so these throw the
  // option errors even in Node, where no Worker exists.
  assert.throws(() => new TinycWorker({ fsStore: {} }), /option "fsStore" cannot work/);
  assert.throws(() => new TinycWorker({ fsStore: {} }), /postMessage/);
  assert.throws(() => new TinycWorker({ storeFactory: () => null }), /option "storeFactory" cannot work/);
  assert.throws(() => new TinycWorker({ loadModule: async () => null }), /option "loadModule" cannot work/);
  assert.throws(() => new TinycWorker({ loadModule: async () => null }), /baseUrl/);
  assert.throws(() => new TinycWorker({ typoOption: 1 }), /unknown option "typoOption"/);
  assert.throws(() => new TinycWorker({ sysroot: { fetchImpl: async () => null } }), /"sysroot\.fetchImpl" cannot work/);
  assert.throws(() => new TinycWorker({ shimModules: [42] }), /"shimModules" must be an array/);
  assert.throws(() => new TinycWorker({ io: { in: () => 'x' } }), /cannot serve a custom io\.in/);
});

test('worker: the default stdin passes the io check (identity through normalizeIO)', async () => {
  await withFakeWorker(async (type) => {
    if (type === 'init') return FAKE_INFO;
    throw new Error(`unexpected request: ${type}`);
  }, async () => {
    // A full normalized io object — the shape _runInWorker passes —
    // carries the shared default stdin and must construct fine.
    const worker = new TinycWorker({ io: createDefaultIO() });
    await worker.init();
    assert.equal(worker.fsBackend, 'opfs');
    worker.terminate();
  });
});

test('worker: VFS and export surface crosses as data', async () => {
  const product = new Uint8Array([0x00, 0x61, 0x73, 0x6d]);
  await withFakeWorker(async (type, payload) => {
    switch (type) {
      case 'init': return FAKE_INFO;
      case 'hasFile': return payload.path === '/out/main.wasm';
      case 'readFile': return product;
      case 'readTextFile': return 'hello\n';
      case 'listFiles': return ['/out/main.wasm', '/src/main.c'];
      case 'exportFile': return product;
      case 'removeFile': case 'clearFiles': case 'whenIdle': return null;
      case 'callMainAsync': return 7;
      default: throw new Error(`unexpected request: ${type}`);
    }
  }, async (ends) => {
    const worker = new TinycWorker({});
    assert.equal(await worker.hasFile('/out/main.wasm'), true);
    assert.equal(await worker.hasFile('/nope.c'), false);
    assert.deepEqual(await worker.readFile('/out/main.wasm'), product);
    assert.equal(await worker.readTextFile('/log.txt'), 'hello\n');
    assert.deepEqual(await worker.listFiles('/'), ['/out/main.wasm', '/src/main.c']);
    assert.deepEqual(await worker.exportFile('/out/main.wasm'), product);
    const blob = await worker.exportBlob('/out/main.wasm');
    assert.equal(blob.size, product.length);
    assert.deepEqual(new Uint8Array(await blob.arrayBuffer()), product);
    assert.equal(await worker.callMainAsync(['https://example.test/main.c']), 7);
    await worker.removeFile('/src/main.c');
    await worker.clearFiles();
    await worker.whenIdle();
    const types = ends[0].sent.map((m) => m.type);
    assert.deepEqual(types, [
      'init', 'hasFile', 'hasFile', 'readFile', 'readTextFile',
      'listFiles', 'exportFile', 'exportFile', 'callMainAsync',
      'removeFile', 'clearFiles', 'whenIdle',
    ]);
    worker.terminate();
  });
});

test('worker: addFileFromUrl and runWasmFile reject function-carrying options by name', async () => {
  await withFakeWorker(async (type) => {
    if (type === 'init') return FAKE_INFO;
    throw new Error(`unexpected request: ${type}`);
  }, async () => {
    const worker = new TinycWorker({});
    await assert.rejects(
      worker.addFileFromUrl('/a.c', 'https://example.test/a.c', { fetchImpl: async () => null }),
      /addFileFromUrl cannot take a fetchImpl option/);
    await assert.rejects(
      worker.runWasmFile('/m.wasm', { shims: {} }),
      /runWasmFile cannot take the "shims" option/);
    await assert.rejects(
      worker.runWasmFile('/m.wasm', { imports: {} }),
      /runWasmFile cannot take the "imports" option/);
    await assert.rejects(
      worker.runWasmFile('/m.wasm', { bogus: 1 }),
      /runWasmFile got an unknown option "bogus"/);
    worker.terminate();
  });
});

test('worker: createState returns a proxy over the state handle protocol', async () => {
  const calls = [];
  await withFakeWorker(async (type, payload) => {
    switch (type) {
      case 'init': return FAKE_INFO;
      case 'createState': return { stateId: 7 };
      case 'stateCall':
        calls.push([payload.stateId, payload.method, payload.args]);
        if (payload.method === 'compileString') return 0;
        if (payload.method === 'getSymbol') return 4242;
        if (payload.method === 'run') return 42;
        return undefined;
      case 'deleteState': return null;
      default: throw new Error(`unexpected request: ${type}`);
    }
  }, async (ends) => {
    const worker = new TinycWorker({});
    const state = await worker.createState();
    assert.equal(await state.compileString('int main(void){return 42;}'), 0);
    state.setOptions('-O1');
    assert.equal(await state.getSymbol('main'), 4242);
    assert.equal(await state.run([], { entry: 'main', stdin: 'abc' }), 42);
    assert.deepEqual(calls, [
      [7, 'compileString', ['int main(void){return 42;}']],
      [7, 'setOptions', ['-O1']],
      [7, 'getSymbol', ['main']],
      [7, 'run', [[], {
        entry: 'main', callArgs: undefined, env: undefined,
        stdin: 'abc', heapBase: undefined, outputPath: undefined,
      }]],
    ]);
    // Function-carrying and nested-delegation options are named.
    await assert.rejects(state.run([], { mode: 'subprocess' }), /mode "subprocess"/);
    await assert.rejects(state.run([], { shims: {} }), /run cannot take the "shims" option/);
    await assert.rejects(
      state.compileStringAsync('x', { fetchImpl: async () => null }),
      /compileStringAsync cannot take a fetchImpl option/);
    assert.throws(() => state.setIO({ out: () => {} }), /setIO cannot work/);
    // delete crosses once; afterwards the proxy refuses locally,
    // by name, without another request.
    await state.delete();
    await state.delete();
    assert.equal(ends[0].sent.filter((m) => m.type === 'deleteState').length, 1);
    const sentBefore = ends[0].sent.length;
    await assert.rejects(state.compileString('int x;'), /has been deleted/);
    assert.equal(ends[0].sent.length, sentBefore);
    worker.terminate();
  });
});

// ---------------------------------------------------------------------
// Compiled products leave through exportFile / exportBlob
// ---------------------------------------------------------------------

test('export: products come out of the virtual FS as bytes and as a Blob', async () => {
  const tinyc = await loadTinycWithNative(makeMock(), { target: 'x86_64-windows' });
  const peBytes = new Uint8Array([0x4d, 0x5a, 0x90, 0x00, 0x03, 0x00]); // "MZ" header
  tinyc.addFileSync('/out/prog.exe', peBytes);
  const out = tinyc.exportFile('/out/prog.exe');
  assert.deepEqual(out, peBytes);
  const blob = tinyc.exportBlob('/out/prog.exe');
  assert.equal(blob.size, peBytes.length);
  assert.deepEqual(new Uint8Array(await blob.arrayBuffer()), peBytes);
  assert.throws(() => tinyc.exportFile('/out/missing.o'), /no such file in virtual FS/);
});

// An Emscripten-faithful FS for the export failure tests: stat
// reports a missing path the way both WasmFS generations do — an
// ErrnoError with errno 44 (ENOENT in Emscripten's numbering).
// readFile of a missing path reports it the same way; readFile of
// a present path throws fake.readError when a test arms one (the
// older WasmFS generation abort()s on any read failure, the
// current one throws the errno itself).
function makeExportFake() {
  const fake = makeFakeEmscripten();
  const errnoError = (errno) => {
    const e = new Error('FS error');
    e.name = 'ErrnoError';
    e.errno = errno;
    return e;
  };
  fake.errnoError = errnoError;
  fake.readError = null;
  fake.FS.stat = (p) => {
    if (!fake.nativeFiles.has(p)) throw errnoError(44);
    return { mode: 0o100644 };
  };
  const serve = fake.FS.readFile;
  fake.FS.readFile = (p) => {
    if (!fake.nativeFiles.has(p)) throw errnoError(44);
    if (fake.readError) throw fake.readError;
    return serve(p);
  };
  return fake;
}

test('export: a module FS read that aborts names the failure instead of serving the mirror', async () => {
  const fake = makeExportFake();
  const tinyc = await loadTinycWithNative(fake);
  tinyc.addFileSync('/out/prog.o', new Uint8Array([1, 2, 3]));
  // The path is present in the module FS and mirrored in the
  // virtual FS. A read that aborts (the older WasmFS generation's
  // failure shape) must surface as a named failure — the mirror
  // copy is not an answer to a failed read.
  fake.readError = new WebAssembly.RuntimeError('Aborted(native code called abort())');
  assert.throws(() => tinyc.exportFile('/out/prog.o'),
    /exportFile: reading \/out\/prog\.o from the native module FS failed: Aborted/);
  await assert.rejects(() => tinyc.exportFileAsync('/out/prog.o'),
    /exportFileAsync: reading \/out\/prog\.o from the native module FS failed: Aborted/);
});

test('export: a module FS read failing with another errno names it', async () => {
  const fake = makeExportFake();
  const tinyc = await loadTinycWithNative(fake);
  tinyc.addFileSync('/out/prog.o', new Uint8Array([1]));
  fake.readError = fake.errnoError(31); // EISDIR in Emscripten's numbering
  assert.throws(() => tinyc.exportFile('/out/prog.o'),
    /exportFile: reading \/out\/prog\.o from the native module FS failed: ErrnoError 31/);
});

test('export: a module FS read throwing a programming error names it', async () => {
  const fake = makeExportFake();
  const tinyc = await loadTinycWithNative(fake);
  tinyc.addFileSync('/out/prog.o', new Uint8Array([1]));
  fake.readError = new TypeError('bogus FS object');
  assert.throws(() => tinyc.exportFile('/out/prog.o'),
    /exportFile: reading \/out\/prog\.o from the native module FS failed: bogus FS object/);
});

test('export: a stat failure other than not-present names it', async () => {
  const fake = makeExportFake();
  const tinyc = await loadTinycWithNative(fake);
  tinyc.addFileSync('/out/prog.o', new Uint8Array([1]));
  fake.FS.stat = () => { throw fake.errnoError(2); };
  assert.throws(() => tinyc.exportFile('/out/prog.o'),
    /exportFile: cannot stat \/out\/prog\.o in the native module FS: ErrnoError 2/);
});

test('export: a path the module FS does not hold falls back to the virtual FS', async () => {
  const fake = makeExportFake();
  const tinyc = await loadTinycWithNative(fake);
  tinyc.addFileSync('/out/prog.o', new Uint8Array([4, 5]));
  fake.nativeFiles.delete('/out/prog.o'); // the module FS lost it; the mirror remains
  assert.deepEqual(tinyc.exportFile('/out/prog.o'), new Uint8Array([4, 5]));
  assert.deepEqual(await tinyc.exportFileAsync('/out/prog.o'), new Uint8Array([4, 5]));
  assert.throws(() => tinyc.exportFile('/out/absent.o'), /no such file in virtual FS/);
  await assert.rejects(() => tinyc.exportFileAsync('/out/absent.o'), /no such file in virtual FS/);
});

test('export: a store-restored file is served from its module FS copy, then its mirror', async () => {
  const backing = new Map();
  const first = await loadTinycWithNative(makeExportFake(), { fsStore: makeFakeFsStore(backing) });
  await first.addFile('/src/cold.c', 'int cold;');

  const fake = makeExportFake();
  const second = await loadTinycWithNative(fake, { fsStore: makeFakeFsStore(backing) });
  // Loading mirrored the restored file into the module FS, and
  // the sync export reads that copy.
  assert.ok(fake.nativeFiles.has('/src/cold.c'));
  assert.deepEqual(second.exportFile('/src/cold.c'), new TextEncoder().encode('int cold;'));
  // With the module FS copy gone, the export falls back to the
  // virtual FS mirror instead of failing.
  fake.nativeFiles.delete('/src/cold.c');
  assert.deepEqual(second.exportFile('/src/cold.c'), new TextEncoder().encode('int cold;'));
  assert.deepEqual(await second.exportFileAsync('/src/cold.c'), new TextEncoder().encode('int cold;'));
});

// ---------------------------------------------------------------------
// Product forms: a compiled product leaves a wasm32 instance
// only in a finished form — the runnable JS bundle for a main
// product, the complete side module file for a library
// ---------------------------------------------------------------------

test('export gate: module forms refuse to leave a wasm32 instance as bytes', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  const body = new Uint8Array([0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00]);
  tinyc.addFileSync('/out/lib.tinyc.js',
    unitEnvelopeText('/out/lib.tinyc.js', unitManifest(body)));
  assert.throws(() => tinyc.exportFile('/out/lib.tinyc.js'),
    /holds a dylink unit[\s\S]*exportRunnableJs/);
  await assert.rejects(() => tinyc.exportFileAsync('/out/lib.tinyc.js'),
    /holds a dylink unit/);
  assert.throws(() => tinyc.exportBlob('/out/lib.tinyc.js'),
    /holds a dylink unit/);
  tinyc.addFileSync('/out/prog.wasm', body);
  assert.throws(() => tinyc.exportFile('/out/prog.wasm'), /holds a wasm module/);
  tinyc.addFileSync('/out/prog.o',
    new Uint8Array([0x7f, 0x45, 0x4c, 0x46, 2, 1, 1, 0]));
  assert.throws(() => tinyc.exportFile('/out/prog.o'), /holds an ELF object/);
  tinyc.addFileSync('/out/libx.a', new TextEncoder().encode('!<arch>\n'));
  assert.throws(() => tinyc.exportFile('/out/libx.a'), /holds an archive/);
  // Ordinary files are not module forms: they read as before.
  tinyc.addFileSync('/out/log.txt', 'guest output');
  assert.deepEqual(tinyc.exportFile('/out/log.txt'),
    new TextEncoder().encode('guest output'));
});

test('export gate: a native-target instance reads its products as bytes', async () => {
  const tinyc = await loadTinycWithNative(makeMock(),
    { target: 'x86_64-linux-gnu' });
  const body = new Uint8Array([0x00, 0x61, 0x73, 0x6d]);
  const text = unitEnvelopeText('/out/lib.tinyc.js', unitManifest(body));
  tinyc.addFileSync('/out/lib.tinyc.js', text);
  assert.deepEqual(tinyc.exportFile('/out/lib.tinyc.js'),
    new TextEncoder().encode(text));
});

test('export gate: a raw unit is refused whatever its flavor; a finished form reads out', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  const body = new Uint8Array([0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00]);
  // A side module's raw unit — with or without a toolchain
  // dependency — is a registration fragment with no runtime
  // of its own: the read refuses it and names the composing
  // export, exactly like a main product's unit.
  const plainText = unitEnvelopeText('/out/libplain.tinyc.js',
    { ...unitManifest(body), flavor: 2 });
  tinyc.addFileSync('/out/libplain.tinyc.js', plainText);
  assert.throws(() => tinyc.exportFile('/out/libplain.tinyc.js'),
    /holds a dylink unit[\s\S]*exportRunnableJs/);
  tinyc.addFileSync('/sysroot/lib/libtcc1.tinyc.js',
    unitEnvelopeText('/sysroot/lib/libtcc1.tinyc.js', unitManifest(body)));
  const fragText = unitEnvelopeText('/out/libfrag.tinyc.js',
    { ...unitManifest(body), flavor: 2, needed: ['libtcc1'] });
  tinyc.addFileSync('/out/libfrag.tinyc.js', fragText);
  assert.throws(() => tinyc.exportFile('/out/libfrag.tinyc.js'),
    /holds a dylink unit[\s\S]*exportRunnableJs/);
  // The finished form exportRunnableJs composes for it is a
  // product file, not a unit: sitting in the FS as a file, it
  // reads out whole.
  const complete = await tinyc.exportRunnableJs('/out/libfrag.tinyc.js',
    { runtime: 'RT' });
  tinyc.addFileSync('/out/libfrag-complete.tinyc.js', complete);
  assert.deepEqual(tinyc.exportFile('/out/libfrag-complete.tinyc.js'),
    new TextEncoder().encode(complete));
});

test('exportRunnableJs: a side module leaves as a complete product file', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  const body = new Uint8Array([0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00]);
  const trailer = (out) => JSON.parse(
    out.match(/TinycProduct\.register\((\{.*\})\);\n?$/)[1]);
  // No toolchain dependency: the file is the runtime, the
  // module's own unit, and a trailer registering it as a
  // library.
  const plainText = unitEnvelopeText('/out/libplain.tinyc.js',
    { ...unitManifest(body), flavor: 2 });
  tinyc.addFileSync('/out/libplain.tinyc.js', plainText);
  const plain = await tinyc.exportRunnableJs('/out/libplain.tinyc.js',
    { runtime: 'RT' });
  assert.ok(plain.startsWith('RT\n'));
  assert.deepEqual(parseManifestEnvelopes(plain, 'test')
    .map((e) => e.key.slice(e.key.lastIndexOf('/') + 1)),
    ['libplain.tinyc.js']);
  assert.equal(trailer(plain).exe, false);
  assert.equal(trailer(plain).dll, true);
  assert.deepEqual(trailer(plain).needed, []);
  assert.deepEqual(trailer(plain).bundled, []);
  // A toolchain dependency: the file carries the toolchain
  // unit as part of its own runtime — its registration before
  // the module's own — and declares nothing for it.
  const tcc1Text = unitEnvelopeText('/sysroot/lib/libtcc1.tinyc.js',
    unitManifest(body));
  tinyc.addFileSync('/sysroot/lib/libtcc1.tinyc.js', tcc1Text);
  const fragText = unitEnvelopeText('/out/libfrag.tinyc.js',
    { ...unitManifest(body), flavor: 2, needed: ['libtcc1'] });
  tinyc.addFileSync('/out/libfrag.tinyc.js', fragText);
  const out = await tinyc.exportRunnableJs('/out/libfrag.tinyc.js',
    { runtime: 'RT' });
  assert.ok(out.startsWith('RT\n'));
  const keys = parseManifestEnvelopes(out, 'test')
    .map((e) => e.key.slice(e.key.lastIndexOf('/') + 1));
  assert.deepEqual(keys, ['libtcc1.tinyc.js', 'libfrag.tinyc.js']);
  assert.equal(trailer(out).exe, false);
  assert.equal(trailer(out).dll, true);
  assert.deepEqual(trailer(out).needed, []);
  assert.deepEqual(trailer(out).bundled, ['libtcc1.tinyc.js']);
});

test('exportRunnableJs: sideModules is not an export option', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  const body = new Uint8Array([0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00]);
  const manifest = { ...unitManifest(body), flavor: 1 };
  tinyc.addFileSync('/out/main.tinyc.js',
    unitEnvelopeText('/out/main.tinyc.js', manifest));
  await assert.rejects(
    () => tinyc.exportRunnableJs('/out/main.tinyc.js',
      { runtime: 'RT', sideModules: ['libside.tinyc.js'] }),
    /options\.sideModules is not an export option/);
});

test('exportRunnableJs: user side modules stay beside the product, declared in its needed list', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  const body = new Uint8Array([0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00]);
  const sideText = unitEnvelopeText('/out/libside.tinyc.js',
    { ...unitManifest(body), flavor: 2 });
  tinyc.addFileSync('/out/libside.tinyc.js', sideText);
  const mainManifest = { ...unitManifest(body), flavor: 1, needed: ['libside.tinyc.js'] };
  tinyc.addFileSync('/out/main.tinyc.js',
    unitEnvelopeText('/out/main.tinyc.js', mainManifest));
  const descriptorOf = (text) => JSON.parse(
    text.match(/TinycProduct\.register\((\{.*\})\);\n?$/s)[1]);
  const out = await tinyc.exportRunnableJs('/out/main.tinyc.js', { runtime: 'RT' });
  const desc = descriptorOf(out);
  // The user's library is a DLL-level product of its own: the
  // descriptor names it, the bundle does not embed it.
  assert.deepEqual(desc.needed, ['libside.tinyc.js']);
  assert.deepEqual(desc.bundled, []);
  assert.ok(!out.includes(sideText.trim()));
  // A user library nothing in the instance provides still
  // exports: the name rides in the needed list and the runtime
  // resolves it beside the bundle, failing there by name when
  // no file is placed there.
  const goneManifest = { ...unitManifest(body), flavor: 1, needed: ['libgone'] };
  tinyc.addFileSync('/out/gone.tinyc.js',
    unitEnvelopeText('/out/gone.tinyc.js', goneManifest));
  const goneOut = await tinyc.exportRunnableJs('/out/gone.tinyc.js', { runtime: 'RT' });
  assert.deepEqual(descriptorOf(goneOut).needed, ['libgone']);
});

// ---------------------------------------------------------------------
// Identity: a product's identity is decided at link time and
// recorded in the unit's manifest (the flavor, and the dual
// bit -rdynamic records); the descriptor carries it into the
// product file, and the loader judges both roles by it — a
// pure library cannot be entered as a program, a pure
// executable cannot be loaded as a library, and a
// dual-identity module passes in both roles.
// ---------------------------------------------------------------------

test('identity: the descriptor records the attributes the link recorded', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  const body = new Uint8Array([0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00]);
  const descriptorOf = (text) => JSON.parse(
    text.match(/TinycProduct\.register\((\{.*\})\);\n?$/s)[1]);
  const attrsOf = async (path, manifest) => {
    tinyc.addFileSync(path, unitEnvelopeText(path, manifest));
    const d = descriptorOf(
      await tinyc.exportRunnableJs(path, { runtime: 'RT' }));
    return { exe: d.exe, dll: d.dll };
  };
  // The current spelling: two independent attributes.
  assert.deepEqual(await attrsOf('/out/exe.tinyc.js',
    { ...unitManifest(body), flavor: 1, exe: 1 }),
    { exe: true, dll: false });
  assert.deepEqual(await attrsOf('/out/bothexe.tinyc.js',
    { ...unitManifest(body), flavor: 1, exe: 1, dll: 1 }),
    { exe: true, dll: true });
  assert.deepEqual(await attrsOf('/out/lib.tinyc.js',
    { ...unitManifest(body), flavor: 2, dll: 1 }),
    { exe: false, dll: true });
  assert.deepEqual(await attrsOf('/out/bothlib.tinyc.js',
    { ...unitManifest(body), flavor: 2, exe: 1, dll: 1 }),
    { exe: true, dll: true });
  // A manifest with no identity keys carries the one
  // attribute its flavor names.
  assert.deepEqual(await attrsOf('/out/plainmain.tinyc.js',
    { ...unitManifest(body), flavor: 1 }),
    { exe: true, dll: false });
  assert.deepEqual(await attrsOf('/out/plainlib.tinyc.js',
    { ...unitManifest(body), flavor: 2 }),
    { exe: false, dll: true });
  // The legacy single-bit spelling ("dual") reads as both
  // attributes, on either flavor.
  assert.deepEqual(await attrsOf('/out/legacyexe.tinyc.js',
    { ...unitManifest(body), flavor: 1, dual: 1 }),
    { exe: true, dll: true });
  assert.deepEqual(await attrsOf('/out/legacylib.tinyc.js',
    { ...unitManifest(body), flavor: 2, dual: 1 }),
    { exe: true, dll: true });
});

test('identity gate: a pure executable unit refuses to load as a library', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/libpure.tinyc.js',
    synthManifest(false, { flavor: 1 }));
  assert.throws(() => h.newProcess().dlopen('pure'),
    /is a pure executable \(linked without -rdynamic\)/);
});

test('identity gate: an executable unit carrying both attributes loads as a library', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/libdual.tinyc.js',
    synthManifest(false, { flavor: 1, exe: 1, dll: 1 }));
  assert.ok(h.newProcess().dlopen('dual') > 0);
});

test('identity gate: the legacy dual spelling reads as both attributes', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/liblegacy.tinyc.js',
    synthManifest(false, { flavor: 1, dual: 1 }));
  assert.ok(h.newProcess().dlopen('legacy') > 0);
});

test('identity gate: a pure library unit refuses to run as a program', () => {
  const h = makeSearchHarness();
  const proc = h.newProcess();
  const bytes = h.unitBytes('/app/main.tinyc.js', synthManifest(true));
  assert.throws(
    () => proc.runMainModule(bytes, { path: '/app/main.tinyc.js' }),
    /is a pure library \(linked -shared without -rdynamic\)/);
});

test('identity gate: a library unit carrying both attributes runs as a program', () => {
  const h = makeSearchHarness();
  const proc = h.newProcess();
  const bytes = h.unitBytes('/app/main.tinyc.js',
    synthManifest(true, { exe: 1, dll: 1 }));
  const result = proc.runMainModule(bytes, { path: '/app/main.tinyc.js' });
  assert.equal(result.exitCode, 42);
});

// ---------------------------------------------------------------------
// Per-target sysroot manifests
// ---------------------------------------------------------------------

// The wasm32-wasi sysroot additionally carries the headers whose
// content serves the wasm backend alone: the four SIMD
// compatibility headers (their intrinsics map onto wasm SIMD128
// builtins) and dlfcn.h / pthread.h, whose own text restricts them
// to the wasm target (the process loader and scheduler are host
// shims there; other targets take these headers from their own
// SDK). stdio.h, string.h, stdlib.h and ctype.h are in this set
// for the same reason: their text restricts them to the wasm
// target, and the surface they declare is the host shim layer's
// supply — the standard streams as fixed handle values, files
// over the process's file space — which only the wasm32 target
// runs against; the other targets take these headers from their
// own SDK. errno.h is in this set for the same reason: its errno
// is a macro over the shim layer's accessor function, a form
// only this target's runtime supplies. The libcurl / PCRE2 / mbedTLS
// headers and the minimal type headers they pull in (time.h,
// inttypes.h, sys/types.h, sys/select.h, sys/time.h,
// sys/socket.h) are in this set for the same reason: the three
// libraries ship for the wasm32 target alone in this package, as
// js-kind units of its sysroot; the other targets link the real
// libraries of their own platforms. Every other target ships the
// shared builtin set overlaid by its own libc header tree -- the
// tree the native dist's include-libc is copied from, recorded
// in the manifest's libcIncludeRoot -- so a native target's
// header surface here is the dist's.
const WASM_ONLY_INCLUDE_PATHS = new Set([
  '/sysroot/include/arm_neon.h',
  '/sysroot/include/ctype.h',
  '/sysroot/include/dlfcn.h',
  '/sysroot/include/emmintrin.h',
  '/sysroot/include/errno.h',
  '/sysroot/include/pthread.h',
  '/sysroot/include/stdio.h',
  '/sysroot/include/stdlib.h',
  '/sysroot/include/string.h',
  '/sysroot/include/wasm_simd128.h',
  '/sysroot/include/xmmintrin.h',
  '/sysroot/include/time.h',
  '/sysroot/include/inttypes.h',
  '/sysroot/include/sys/types.h',
  '/sysroot/include/sys/select.h',
  '/sysroot/include/sys/time.h',
  '/sysroot/include/sys/socket.h',
  '/sysroot/include/curl/curl.h',
  '/sysroot/include/curl/curlver.h',
  '/sysroot/include/curl/system.h',
  '/sysroot/include/curl/easy.h',
  '/sysroot/include/curl/multi.h',
  '/sysroot/include/curl/urlapi.h',
  '/sysroot/include/curl/options.h',
  '/sysroot/include/curl/header.h',
  '/sysroot/include/curl/websockets.h',
  '/sysroot/include/curl/mprintf.h',
  '/sysroot/include/curl/typecheck-gcc.h',
  '/sysroot/include/pcre2.h',
  '/sysroot/include/arpa/inet.h',
  '/sysroot/include/netdb.h',
  '/sysroot/include/netinet/in.h',
  '/sysroot/include/netinet/tcp.h',
  '/sysroot/include/netinet/udp.h',
  '/sysroot/include/poll.h',
  '/sysroot/include/sys/ioctl.h',
  '/sysroot/include/sys/poll.h',
  '/sysroot/include/sys/un.h',
  '/sysroot/include/tinyc_mbedtls_accel.h',
  '/sysroot/include/mbedtls/aes.h',
  '/sysroot/include/mbedtls/aria.h',
  '/sysroot/include/mbedtls/asn1.h',
  '/sysroot/include/mbedtls/asn1write.h',
  '/sysroot/include/mbedtls/base64.h',
  '/sysroot/include/mbedtls/bignum.h',
  '/sysroot/include/mbedtls/block_cipher.h',
  '/sysroot/include/mbedtls/build_info.h',
  '/sysroot/include/mbedtls/camellia.h',
  '/sysroot/include/mbedtls/ccm.h',
  '/sysroot/include/mbedtls/chacha20.h',
  '/sysroot/include/mbedtls/chachapoly.h',
  '/sysroot/include/mbedtls/check_config.h',
  '/sysroot/include/mbedtls/cipher.h',
  '/sysroot/include/mbedtls/cmac.h',
  '/sysroot/include/mbedtls/compat-2.x.h',
  '/sysroot/include/mbedtls/config_adjust_legacy_crypto.h',
  '/sysroot/include/mbedtls/config_adjust_legacy_from_psa.h',
  '/sysroot/include/mbedtls/config_adjust_psa_from_legacy.h',
  '/sysroot/include/mbedtls/config_adjust_psa_superset_legacy.h',
  '/sysroot/include/mbedtls/config_adjust_ssl.h',
  '/sysroot/include/mbedtls/config_adjust_x509.h',
  '/sysroot/include/mbedtls/config_psa.h',
  '/sysroot/include/mbedtls/constant_time.h',
  '/sysroot/include/mbedtls/ctr_drbg.h',
  '/sysroot/include/mbedtls/debug.h',
  '/sysroot/include/mbedtls/des.h',
  '/sysroot/include/mbedtls/dhm.h',
  '/sysroot/include/mbedtls/ecdh.h',
  '/sysroot/include/mbedtls/ecdsa.h',
  '/sysroot/include/mbedtls/ecjpake.h',
  '/sysroot/include/mbedtls/ecp.h',
  '/sysroot/include/mbedtls/entropy.h',
  '/sysroot/include/mbedtls/error.h',
  '/sysroot/include/mbedtls/gcm.h',
  '/sysroot/include/mbedtls/hkdf.h',
  '/sysroot/include/mbedtls/hmac_drbg.h',
  '/sysroot/include/mbedtls/lms.h',
  '/sysroot/include/mbedtls/mbedtls_config.h',
  '/sysroot/include/mbedtls/md.h',
  '/sysroot/include/mbedtls/md5.h',
  '/sysroot/include/mbedtls/memory_buffer_alloc.h',
  '/sysroot/include/mbedtls/net_sockets.h',
  '/sysroot/include/mbedtls/nist_kw.h',
  '/sysroot/include/mbedtls/oid.h',
  '/sysroot/include/mbedtls/pem.h',
  '/sysroot/include/mbedtls/pk.h',
  '/sysroot/include/mbedtls/pkcs12.h',
  '/sysroot/include/mbedtls/pkcs5.h',
  '/sysroot/include/mbedtls/pkcs7.h',
  '/sysroot/include/mbedtls/platform.h',
  '/sysroot/include/mbedtls/platform_time.h',
  '/sysroot/include/mbedtls/platform_util.h',
  '/sysroot/include/mbedtls/poly1305.h',
  '/sysroot/include/mbedtls/private_access.h',
  '/sysroot/include/mbedtls/psa_util.h',
  '/sysroot/include/mbedtls/ripemd160.h',
  '/sysroot/include/mbedtls/rsa.h',
  '/sysroot/include/mbedtls/sha1.h',
  '/sysroot/include/mbedtls/sha256.h',
  '/sysroot/include/mbedtls/sha3.h',
  '/sysroot/include/mbedtls/sha512.h',
  '/sysroot/include/mbedtls/ssl.h',
  '/sysroot/include/mbedtls/ssl_cache.h',
  '/sysroot/include/mbedtls/ssl_ciphersuites.h',
  '/sysroot/include/mbedtls/ssl_cookie.h',
  '/sysroot/include/mbedtls/ssl_ticket.h',
  '/sysroot/include/mbedtls/threading.h',
  '/sysroot/include/mbedtls/timing.h',
  '/sysroot/include/mbedtls/version.h',
  '/sysroot/include/mbedtls/x509.h',
  '/sysroot/include/mbedtls/x509_crl.h',
  '/sysroot/include/mbedtls/x509_crt.h',
  '/sysroot/include/mbedtls/x509_csr.h',
  '/sysroot/include/psa/build_info.h',
  '/sysroot/include/psa/crypto.h',
  '/sysroot/include/psa/crypto_adjust_auto_enabled.h',
  '/sysroot/include/psa/crypto_adjust_config_dependencies.h',
  '/sysroot/include/psa/crypto_adjust_config_key_pair_types.h',
  '/sysroot/include/psa/crypto_adjust_config_synonyms.h',
  '/sysroot/include/psa/crypto_builtin_composites.h',
  '/sysroot/include/psa/crypto_builtin_key_derivation.h',
  '/sysroot/include/psa/crypto_builtin_primitives.h',
  '/sysroot/include/psa/crypto_compat.h',
  '/sysroot/include/psa/crypto_config.h',
  '/sysroot/include/psa/crypto_driver_common.h',
  '/sysroot/include/psa/crypto_driver_contexts_composites.h',
  '/sysroot/include/psa/crypto_driver_contexts_key_derivation.h',
  '/sysroot/include/psa/crypto_driver_contexts_primitives.h',
  '/sysroot/include/psa/crypto_extra.h',
  '/sysroot/include/psa/crypto_legacy.h',
  '/sysroot/include/psa/crypto_platform.h',
  '/sysroot/include/psa/crypto_se_driver.h',
  '/sysroot/include/psa/crypto_sizes.h',
  '/sysroot/include/psa/crypto_struct.h',
  '/sysroot/include/psa/crypto_types.h',
  '/sysroot/include/psa/crypto_values.h',
]);
const sharedIncludeFiles = sysrootManifest.includeFiles.filter(
  (e) => !WASM_ONLY_INCLUDE_PATHS.has(e.path));

// Each native target's libc header tree: the tree build.sh
// copies into the dist's include-libc for that target.
const LIBC_INCLUDE_ROOTS = {
  'x86_64-linux-gnu': '../../vendor-glibc/x86_64-linux-gnu/include',
  'aarch64-linux-gnu': '../../vendor-glibc/aarch64-linux-gnu/include',
  'riscv64-linux-gnu': '../../vendor-glibc/riscv64-linux-gnu/include',
  'aarch64-linux-android': '../../vendor-android/include',
  'x86_64-linux-android': '../../vendor-android/include',
  'arm64-apple-darwin': '../../vendor-darwin/include',
  'x86_64-apple-darwin': '../../vendor-darwin/include',
  'x86_64-windows': '../../vendor-tinycc/win32/include',
  'x86_64-none': '../../freestanding-include',
  'aarch64-none': '../../freestanding-include',
  'riscv64-none': '../../freestanding-include',
};

// The link inputs each target's sysroot carries next to
// libtcc1.a: the files of sysroot-lib/<target>/, generated by
// gen_sysroot_lib.py from the same platform sources the native
// dist bundles. wasm32-wasi carries its default libraries as
// true static archives like every other target, plus the
// libtcc1 unit, the wasm form of the runtime archive the other
// targets carry as libtcc1.a, loaded into every process
// before the main module.
const EXPECTED_LIB_SOURCES = {
  'wasm32-wasi': [
    'libcurl.a',
    'libpcre2.a',
    'libmbedcrypto.a',
    'libmbedx509.a', 'libmbedtls.a',
    'libpqc.a',
    'libtinycoro.a',
    'libtcc1.tinyc.js',
  ],
  // The none targets carry no sysroot-lib/ directory: their
  // extra link inputs are dist build products (the platform
  // library, the flat start shim and the flat compiler
  // library), listed in the manifest after libtcc1.a in this
  // order. The service image is not among them: since round
  // 213 it is a separate component, named by the manifest's
  // serviceImage entry and fetched only when a flat link
  // references the service surface.
  'x86_64-none': ['libtinycplat.a', 'flatstart.o', 'libtcc.a'],
  'aarch64-none': ['libtinycplat.a', 'flatstart.o', 'libtcc.a'],
  'riscv64-none': ['libtinycplat.a', 'flatstart.o', 'libtcc.a'],
};

test('sysroot: every supported target has a manifest with its own lib source', () => {
  for (const target of SUPPORTED_TARGETS) {
    const url = new URL(`./sysroot-manifests/${target}.json`, import.meta.url);
    const manifest = JSON.parse(readFileSync(url, 'utf8'));
    assert.equal(manifest.target, target);
    assert.equal(manifest.includeDir, sysrootManifest.includeDir);
    if (target === 'wasm32-wasi') {
      assert.deepEqual(manifest.includeFiles, sysrootManifest.includeFiles);
    } else if (target.endsWith('-none')) {
      // The cpu-only targets ship the freestanding set: the
      // builtin headers overlaid by the freestanding-include
      // tree, with no libc tree behind them.  tgmath.h is not
      // in the set (its content is wrappers over math.h and
      // complex.h, neither of which the set carries), and
      // neither are the hosted headers the other targets take
      // from their libc trees -- assert.h among them: its
      // failure function has no provider in the libraries
      // these targets ship.
      assert.equal(manifest.libcIncludeRoot, 'freestanding-include');
      assert.equal(manifest.builtinHeadersFirst, true);
      const rootUrl = new URL(LIBC_INCLUDE_ROOTS[target] + '/', import.meta.url);
      const treeFiles = readdirSync(rootUrl, { recursive: true })
        .filter((n) => statSync(new URL(n, rootUrl)).isFile());
      const vendorInclude = new URL('../../vendor-tinycc/include/', import.meta.url);
      const expected = new Map();
      for (const n of readdirSync(vendorInclude)) {
        if (n === 'tgmath.h') continue;
        expected.set(`/sysroot/include/${n}`, `include/${n}`);
      }
      expected.set('/sysroot/include/tcclib.h', 'tcclib.h');
      for (const rel of treeFiles) {
        const r = rel.split('\\').join('/');
        expected.set(`/sysroot/include/${r}`, `include/${r}`);
      }
      assert.deepEqual(
        manifest.includeFiles.map((e) => [e.path, e.source]),
        [...expected.entries()].sort((a, b) => (a[0] < b[0] ? -1 : 1)),
        `${target}: freestanding include set differs`);
      const lookupDirs = [
        rootUrl,
        new URL('../../wasm-backend/include/', import.meta.url),
        new URL('../../vendor-tinycc/include/', import.meta.url),
      ];
      for (const e of manifest.includeFiles) {
        if (e.source === 'tcclib.h') continue;
        assert.ok(e.source.startsWith('include/'), e.source);
        const name = e.source.slice('include/'.length);
        assert.ok(lookupDirs.some((d) => existsSync(new URL(name, d))),
          `${target}: ${e.source} does not resolve`);
      }
    } else {
      // The include set is the shared builtin set overlaid by
      // the target's whole libc header tree: every tree file is
      // listed, every builtin path is listed, and every listed
      // source resolves -- in the target's libc root first,
      // then the builtin roots, tcclib.h from vendor-tinycc.
      assert.equal(manifest.libcIncludeRoot,
        LIBC_INCLUDE_ROOTS[target].replace(/^\.\.\/\.\.\//, ''));
      const rootUrl = new URL(LIBC_INCLUDE_ROOTS[target] + '/', import.meta.url);
      const treeFiles = readdirSync(rootUrl, { recursive: true })
        .filter((n) => statSync(new URL(n, rootUrl)).isFile());
      const byPath = new Map(manifest.includeFiles.map((e) => [e.path, e]));
      for (const rel of treeFiles) {
        const p = `/sysroot/include/${rel.split('\\').join('/')}`;
        assert.equal(byPath.get(p)?.source, `include/${rel.split('\\').join('/')}`,
          `${target}: libc tree file not in manifest: ${rel}`);
      }
      for (const e of sharedIncludeFiles) {
        assert.ok(byPath.has(e.path), `${target}: builtin header missing: ${e.path}`);
      }
      // Every header of vendor-tinycc/include -- the directory
      // the native dist ships as its include/ -- is listed too.
      const vendorInclude = new URL('../../vendor-tinycc/include/', import.meta.url);
      for (const n of readdirSync(vendorInclude)) {
        assert.ok(byPath.has(`/sysroot/include/${n}`),
          `${target}: vendor-tinycc header missing: ${n}`);
      }
      if (target.endsWith('-linux-android')) {
        assert.equal(manifest.builtinHeadersFirst, true);
        assert.deepEqual(manifest.extraIncludeDirs,
          [`/sysroot/include/${target}`]);
      }
      const lookupDirs = [
        rootUrl,
        new URL('../../wasm-backend/include/', import.meta.url),
        new URL('../../vendor-tinycc/include/', import.meta.url),
      ];
      for (const e of manifest.includeFiles) {
        if (e.source === 'tcclib.h') continue;
        assert.ok(e.source.startsWith('include/'), e.source);
        const name = e.source.slice('include/'.length);
        assert.ok(lookupDirs.some((d) => existsSync(new URL(name, d))),
          `${target}: ${e.source} does not resolve`);
      }
    }
    const expectedLibs = EXPECTED_LIB_SOURCES[target]
      ?? readdirSync(new URL(`./sysroot-lib/${target}/`, import.meta.url)).sort();
    assert.deepEqual(manifest.libFiles.map((e) => e.source), [
      `lib/${target}/libtcc1.a`,
      ...expectedLibs.map((n) => `lib/${target}/${n}`),
    ]);
    assert.equal(manifest.libFiles[0].path, '/sysroot/lib/libtcc1.a');
    for (const e of manifest.libFiles) {
      assert.equal(e.path, `/sysroot/lib/${e.source.split('/').pop()}`);
      assert.equal(e.binary, true);
    }
    // Round 213: the service image rides its own manifest field,
    // not libFiles, on exactly the flat targets. Round 236: the
    // field names the peer image, and a second field names its
    // partition plan - the deployment pair.
    if (target.endsWith('-none')) {
      const arch = target.slice(0, -'-none'.length);
      assert.deepEqual(manifest.serviceImage, {
        binary: true,
        path: `/sysroot/lib/service-${arch}-peer-none.img`,
        source: `lib/${target}/service-${arch}-peer-none.img`,
      });
      assert.deepEqual(manifest.servicePlan, {
        binary: true,
        path: `/sysroot/lib/peerplan-${arch}.bin`,
        source: `lib/${target}/peerplan-${arch}.bin`,
      });
    } else {
      assert.equal(manifest.serviceImage, undefined);
      assert.equal(manifest.servicePlan, undefined);
    }
  }
});

test('sysroot: loadServiceImage fetches the svcimg envelope on demand only', async () => {
  const target = 'x86_64-none';
  const imgBytes = new Uint8Array([1, 2, 3, 4, 5]);
  const planBytes = new Uint8Array([6, 7, 8]);
  const files = {
    'lib/x86_64-none/service-x86_64-peer-none.img':
      Buffer.from(imgBytes).toString('base64'),
    'lib/x86_64-none/peerplan-x86_64.bin':
      Buffer.from(planBytes).toString('base64'),
  };
  const fetched = [];
  const fetchImpl = async (url) => {
    fetched.push(String(url));
    if (String(url).endsWith(`svcimg-${target}.tinyc.js`)) {
      return {
        ok: true,
        status: 200,
        text: async () => envelopeText(`svcimg-${target}`,
          { files, contentHash: 'imghash' }),
      };
    }
    return { ok: false, status: 404, text: async () => 'not found' };
  };
  delete globalThis.__TINYC_ASSET_REGISTRY__;
  const tinyc = await loadTinycWithNative(makeMock(), {
    target,
    sysroot: {
      manifest: { includeFiles: [], libFiles: [], includeDir: '/sysroot/include' },
      baseUrl: 'https://example.test/sys/',
      fetchImpl,
    },
  });
  // Loading the instance and its sysroot fetched no svcimg
  // envelope, and the image is not staged.
  assert.ok(!fetched.some((u) => u.includes('svcimg-')),
    `unexpected svcimg fetch during load: ${fetched}`);
  assert.equal(tinyc.hasFile('/sysroot/lib/service-x86_64-peer-none.img'), false);
  assert.equal(tinyc.hasFile('/sysroot/lib/peerplan-x86_64.bin'), false);
  // The explicit fetch stages exactly the pair, from exactly
  // the svcimg envelope.
  assert.equal(await tinyc.loadServiceImage(), true);
  assert.deepEqual(
    fetched.filter((u) => u.includes('svcimg-')),
    ['https://example.test/sys/svcimg-x86_64-none.tinyc.js']);
  assert.deepEqual(
    tinyc.readFile('/sysroot/lib/service-x86_64-peer-none.img'), imgBytes);
  assert.deepEqual(
    tinyc.readFile('/sysroot/lib/peerplan-x86_64.bin'), planBytes);
  // A second call is served from the staged file: no new fetch.
  assert.equal(await tinyc.loadServiceImage(), false);
  assert.equal(fetched.filter((u) => u.includes('svcimg-')).length, 1);
  delete globalThis.__TINYC_ASSET_REGISTRY__;
});

test('sysroot: loadServiceImage rejects a target with no service image', async () => {
  const tinyc = await loadTinycWithNative(makeMock());
  await assert.rejects(tinyc.loadServiceImage(), /has no service image/);
});

test('sysroot: loadSysrootManifest returns the per-target manifest', async () => {
  const m = await loadSysrootManifest('riscv64-linux-gnu');
  assert.equal(m.target, 'riscv64-linux-gnu');
  assert.equal(m.libFiles[0].source, 'lib/riscv64-linux-gnu/libtcc1.a');
  const d = await loadSysrootManifest('wasm32-wasi');
  assert.equal(d, sysrootManifest);
});

test('sysroot: android and darwin manifests resolve through loadSysrootManifest', async () => {
  const android = await loadSysrootManifest('aarch64-linux-android');
  assert.equal(android.target, 'aarch64-linux-android');
  assert.equal(android.libc, 'bionic');
  assert.equal(android.androidApi, 30);
  assert.equal(android.dynamicLinker, '/system/bin/linker64');
  assert.equal(android.libFiles[0].source, 'lib/aarch64-linux-android/libtcc1.a');
  const androidX64 = await loadSysrootManifest('x86_64-linux-android');
  assert.equal(androidX64.libc, 'bionic');
  assert.equal(androidX64.dynamicLinker, '/system/bin/linker64');
  // Darwin manifests carry TCC's own headers plus the package's
  // Darwin header set; the full SDK headers come from the user's
  // local SDK, marked in the manifest.
  const darwin = await loadSysrootManifest('arm64-apple-darwin');
  assert.equal(darwin.target, 'arm64-apple-darwin');
  assert.equal(darwin.systemHeaders, 'user-sdk');
  assert.equal(darwin.libcIncludeRoot, 'vendor-darwin/include');
  const darwinX64 = await loadSysrootManifest('x86_64-apple-darwin');
  assert.equal(darwinX64.systemHeaders, 'user-sdk');
});

test('sysroot: outputs field matches the target format family', () => {
  const ELF = {
    exe: { format: 'ELF executable', ext: '' },
    obj: { format: 'ELF relocatable', ext: '.o' },
    shared: { format: 'ELF shared object', ext: '.so' },
    ar: { format: 'ar archive', ext: '.a' },
  };
  const MACHO = {
    exe: { format: 'Mach-O executable', ext: '' },
    obj: { format: 'Mach-O object', ext: '.o' },
    shared: { format: 'Mach-O dylib', ext: '.dylib' },
    ar: { format: 'ar archive', ext: '.a' },
  };
  const expected = {
    'wasm32-wasi': { module: { format: 'WebAssembly', ext: '.wasm' } },
    'x86_64-linux-gnu': ELF,
    'aarch64-linux-gnu': ELF,
    'riscv64-linux-gnu': ELF,
    'aarch64-linux-android': ELF,
    'x86_64-linux-android': ELF,
    'x86_64-windows': {
      exe: { format: 'PE executable', ext: '.exe' },
      obj: { format: 'COFF object', ext: '.o' },
      shared: { format: 'PE DLL', ext: '.dll' },
      ar: { format: 'ar archive', ext: '.a' },
    },
    'arm64-apple-darwin': MACHO,
    'x86_64-apple-darwin': MACHO,
    'x86_64-none': {
      exe: { format: 'flat binary image', ext: '.bin' },
      obj: { format: 'ELF relocatable', ext: '.o' },
      ar: { format: 'ar archive', ext: '.a' },
    },
    'aarch64-none': {
      exe: { format: 'flat binary image', ext: '.bin' },
      obj: { format: 'ELF relocatable', ext: '.o' },
      ar: { format: 'ar archive', ext: '.a' },
    },
    'riscv64-none': {
      exe: { format: 'flat binary image', ext: '.bin' },
      obj: { format: 'ELF relocatable', ext: '.o' },
      ar: { format: 'ar archive', ext: '.a' },
    },
  };
  for (const target of SUPPORTED_TARGETS) {
    const url = new URL(`./sysroot-manifests/${target}.json`, import.meta.url);
    const manifest = JSON.parse(readFileSync(url, 'utf8'));
    assert.deepEqual(manifest.outputs, expected[target], target);
  }
});

test('sysroot: loading a target sysroot retrieves its envelope and registers its include dir', async () => {
  const fetched = [];
  const fetchImpl = await sysrootEnvelopeFetch('x86_64-windows', fetched);
  const mock = makeMock();
  const tinyc = await loadTinycWithNative(mock, {
    target: 'x86_64-windows',
    sysroot: { fetchImpl, includeBinaries: true },
  });
  // The sysroot's content stamp is retrieved first (one small
  // file), then the whole sysroot arrives as one envelope file,
  // retrieved once — never one request per sysroot file.
  assert.deepEqual(fetched.length, 2);
  assert.ok(fetched[0].endsWith('/sysroot/sysroot-x86_64-windows.stamp.tinyc.js'),
    fetched.join(','));
  assert.ok(fetched[1].endsWith('/sysroot/sysroot-x86_64-windows.tinyc.js'),
    fetched.join(','));
  assert.ok(tinyc.fs.hasFile('/sysroot/lib/libtcc1.a'));
  assert.ok(tinyc.fs.hasFile('/sysroot/include/stddef.h'));
  const state = tinyc.createState();
  const inc = callsNamed(mock, 'tcc_add_include_path').map((c) => c[2]);
  assert.ok(inc.includes('/sysroot/include'));
  state.delete();
  delete globalThis.__TINYC_ASSET_REGISTRY__;
});

// ---------------------------------------------------------------------
// Compiler asset envelopes (design §14): the compiler module and
// the sysroot ship only as envelope files that register their
// payload in __TINYC_ASSET_REGISTRY__. The script transport injects
// them; the fetch transport reads the same files as text and parses
// the payload out without executing it.
// ---------------------------------------------------------------------

/** A document stub whose script elements "load" by running the
 *  given register callback (the envelope file's side effect) and
 *  then firing onload. */
function stubScriptDocument(register) {
  const doc = {
    createElement: () => ({}),
    head: {
      appendChild: (el) => {
        register(el.src);
        queueMicrotask(() => el.onload && el.onload());
        el.remove = () => {};
      },
    },
  };
  return doc;
}

test('assets: sysroot loads from its envelope under the script transport', async () => {
  const headerBytes = new TextEncoder().encode('#define FROM_ENVELOPE 1\n');
  const b64 = Buffer.from(headerBytes).toString('base64');
  const prevDocument = globalThis.document;
  globalThis.document = stubScriptDocument(() => {
    const registry = (globalThis.__TINYC_ASSET_REGISTRY__ ??= Object.create(null));
    registry['sysroot-wasm32-wasi'] = { files: { 'include/x.h': b64 } };
  });
  try {
    const tinyc = await loadTinycWithNative(makeMock(), {
      fsStore: makeFakeFsStore(new Map()),
      sysroot: {
        transport: 'script',
        manifest: {
          includeDir: '/sysroot/include',
          includeFiles: [{ path: '/sysroot/include/x.h', source: 'include/x.h' }],
          libFiles: [],
        },
      },
    });
    assert.equal(
      tinyc.fs.readTextFile('/sysroot/include/x.h'),
      '#define FROM_ENVELOPE 1\n');
  } finally {
    globalThis.document = prevDocument;
    delete globalThis.__TINYC_ASSET_REGISTRY__;
  }
});

test('assets: a sysroot file missing from the envelope is a named load failure', async () => {
  const prevDocument = globalThis.document;
  globalThis.document = stubScriptDocument(() => {
    const registry = (globalThis.__TINYC_ASSET_REGISTRY__ ??= Object.create(null));
    registry['sysroot-wasm32-wasi'] = { files: {} };
  });
  try {
    await assert.rejects(
      loadTinycWithNative(makeMock(), {
        fsStore: makeFakeFsStore(new Map()),
        sysroot: {
          transport: 'script',
          manifest: {
            includeDir: '/sysroot/include',
            includeFiles: [{ path: '/sysroot/include/x.h', source: 'include/x.h' }],
            libFiles: [],
          },
        },
      }),
      /sysroot file "include\/x\.h" is missing from the asset envelope/);
  } finally {
    globalThis.document = prevDocument;
    delete globalThis.__TINYC_ASSET_REGISTRY__;
  }
});

test('assets: the compiler module loads from its envelope under the script transport', async () => {
  const mock = makeMock();
  let factoryOpts = null;
  const glue = `export default function factory(opts) {
    globalThis.__ENVELOPE_FACTORY_OPTS__ = opts;
    return globalThis.__ENVELOPE_MOCK__;
  }`;
  globalThis.__ENVELOPE_MOCK__ = mock;
  const prevDocument = globalThis.document;
  globalThis.document = stubScriptDocument(() => {
    const registry = (globalThis.__TINYC_ASSET_REGISTRY__ ??= Object.create(null));
    registry['tcc-riscv64-linux-gnu'] = {
      glue,
      wasm: Buffer.from([0, 97, 115, 109]).toString('base64'),
    };
  });
  try {
    const tinyc = await loadTinyc({
      target: 'riscv64-linux-gnu',
      transport: 'script',
      fsStore: makeFakeFsStore(new Map()),
    });
    assert.equal(tinyc.target, 'riscv64-linux-gnu');
    factoryOpts = globalThis.__ENVELOPE_FACTORY_OPTS__;
    assert.equal(typeof factoryOpts.instantiateWasm, 'function');
    assert.equal(typeof factoryOpts.print, 'function');
  } finally {
    globalThis.document = prevDocument;
    delete globalThis.__TINYC_ASSET_REGISTRY__;
    delete globalThis.__ENVELOPE_MOCK__;
    delete globalThis.__ENVELOPE_FACTORY_OPTS__;
    clearTargetModuleCache();
  }
});

test('assets: sysroot loads from its envelope under the fetch transport', async () => {
  const headerBytes = new TextEncoder().encode('#define FROM_ENVELOPE 1\n');
  const b64 = Buffer.from(headerBytes).toString('base64');
  const fetched = [];
  const fetchImpl = async (url) => {
    fetched.push(String(url));
    return {
      ok: true,
      status: 200,
      text: async () => envelopeText(
        'sysroot-wasm32-wasi', { files: { 'include/x.h': b64 } }),
    };
  };
  try {
    const tinyc = await loadTinycWithNative(makeMock(), {
      fsStore: makeFakeFsStore(new Map()),
      sysroot: {
        fetchImpl,
        manifest: {
          includeDir: '/sysroot/include',
          includeFiles: [{ path: '/sysroot/include/x.h', source: 'include/x.h' }],
          libFiles: [],
        },
      },
    });
    assert.equal(
      tinyc.fs.readTextFile('/sysroot/include/x.h'),
      '#define FROM_ENVELOPE 1\n');
    // Two requests: the sysroot's content stamp, then the
    // envelope itself — never one per file.
    assert.equal(fetched.length, 2);
    assert.ok(fetched[0].endsWith('sysroot/sysroot-wasm32-wasi.stamp.tinyc.js'),
      fetched[0]);
    assert.ok(fetched[1].endsWith('sysroot/sysroot-wasm32-wasi.tinyc.js'),
      fetched[1]);
  } finally {
    delete globalThis.__TINYC_ASSET_REGISTRY__;
  }
});

test('assets: the compiler module loads from its envelope under the fetch transport', async () => {
  const mock = makeMock();
  const glue = `export default function factory(opts) {
    globalThis.__ENVELOPE_FACTORY_OPTS__ = opts;
    return globalThis.__ENVELOPE_MOCK__;
  }`;
  globalThis.__ENVELOPE_MOCK__ = mock;
  const fetched = [];
  const prevFetch = globalThis.fetch;
  globalThis.fetch = async (url) => {
    fetched.push(String(url));
    return {
      ok: true,
      status: 200,
      text: async () => envelopeText('tcc-riscv64-linux-gnu', {
        glue,
        wasm: Buffer.from([0, 97, 115, 109]).toString('base64'),
      }),
    };
  };
  try {
    const tinyc = await loadTinyc({
      target: 'riscv64-linux-gnu',
      transport: 'fetch',
      fsStore: makeFakeFsStore(new Map()),
    });
    assert.equal(tinyc.target, 'riscv64-linux-gnu');
    const factoryOpts = globalThis.__ENVELOPE_FACTORY_OPTS__;
    assert.equal(typeof factoryOpts.instantiateWasm, 'function');
    assert.equal(typeof factoryOpts.print, 'function');
    assert.equal(fetched.length, 1);
    assert.ok(fetched[0].endsWith('tcc-riscv64-linux-gnu.tinyc.js'),
      fetched[0]);
  } finally {
    globalThis.fetch = prevFetch;
    delete globalThis.__TINYC_ASSET_REGISTRY__;
    delete globalThis.__ENVELOPE_MOCK__;
    delete globalThis.__ENVELOPE_FACTORY_OPTS__;
    clearTargetModuleCache();
  }
});

// ---------------------------------------------------------------------
// Dylink loader: memory cache for units whose write-back failed
//
// The loader's resolution is TinycProcess._prefetchClosure (the
// first step of loadModule): local sources, then retrieval, then
// a best-effort write-back into the attached instance's virtual
// FS. The harness attaches a fake instance whose FS is a Map with
// a switchable write failure, and stubs the global fetch the
// transport reads, counting every retrieval.
// ---------------------------------------------------------------------

/** A dylink unit manifest over arbitrary body bytes, in the form
 *  the loader validates: version 1, base64 body, its SHA-256. */
function unitManifest(bodyBytes) {
  return {
    version: 1,
    flavor: 0,
    body: Buffer.from(bodyBytes).toString('base64'),
    hash: createHash('sha256').update(bodyBytes).digest('hex'),
    mem_size: 1024,
    mem_align: 16,
    bss_off: 1024,
    bss_size: 0,
    table_size: 0,
    needed: [],
    exports: [],
  };
}

/** The unit file's envelope text: the form the write-back stores
 *  and the envelope parser reads back. */
function unitEnvelopeText(canonical, manifest) {
  return (
    'globalThis.__TINYC_DYLINK_REGISTRY__ ??= Object.create(null);\n' +
    `globalThis.__TINYC_DYLINK_REGISTRY__[${JSON.stringify(canonical)}] = ` +
    `${JSON.stringify(manifest)};\n`
  );
}

function makeLoaderHarness(canonical, bodyBytes) {
  const files = new Map();
  const fs = {
    failWrites: false,
    hasFile: (p) => files.has(p),
    readFile: (p) => files.get(p) ?? null,
    addFileSync: (p, content) => {
      if (fs.failWrites) throw new Error('tinyc test: store write failed');
      files.set(p, typeof content === 'string'
        ? new TextEncoder().encode(content) : content);
      return p;
    },
    removeFile: (p) => files.delete(p),
  };
  const fetched = [];
  const envelope = unitEnvelopeText(canonical, unitManifest(bodyBytes));
  const fetchStub = async (url) => {
    fetched.push(String(url));
    return { ok: true, status: 200, text: async () => envelope };
  };
  const tinyc = { fs }; // one attached instance shared by every process
  const newProcess = () => new TinycProcess({
    tinyc, baseUrl: 'https://libs.example.test/', transport: 'fetch',
  });
  return { files, fs, fetched, fetchStub, newProcess };
}

async function withLoaderFetch(stub, fn) {
  const prevFetch = globalThis.fetch;
  globalThis.fetch = stub;
  try {
    return await fn();
  } finally {
    globalThis.fetch = prevFetch;
  }
}

test('loader cache: a failed write-back is served from memory, not refetched', async () => {
  const canonical = '/sysroot/libmem-a.tinyc.js';
  const body = new Uint8Array([1, 2, 3, 4, 5]);
  const h = makeLoaderHarness(canonical, body);
  h.fs.failWrites = true;
  await withLoaderFetch(h.fetchStub, async () => {
    await h.newProcess()._prefetchClosure(canonical);
    assert.equal(h.fetched.length, 1);
    const proc2 = h.newProcess();
    await proc2._prefetchClosure(canonical);
    assert.equal(h.fetched.length, 1); // memory hit: no second fetch
    assert.deepEqual(proc2._libraryLocal(canonical).bodyBytes, body);
  });
});

test('loader cache: a successful write-back leaves no memory copy', async () => {
  const canonical = '/sysroot/libmem-b.tinyc.js';
  const h = makeLoaderHarness(canonical, new Uint8Array([9, 8, 7]));
  await withLoaderFetch(h.fetchStub, async () => {
    await h.newProcess()._prefetchClosure(canonical);
    assert.equal(h.fetched.length, 1);
    assert.equal(h.fs.hasFile(canonical), true);
    h.fs.removeFile(canonical); // the sysroot copy is deleted
    await h.newProcess()._prefetchClosure(canonical);
    assert.equal(h.fetched.length, 2); // no memory copy: fetched again
  });
});

test('loader cache: after a failed write-back the unit loads with no sysroot copy', async () => {
  const canonical = '/sysroot/libmem-c.tinyc.js';
  const body = new Uint8Array([3, 1, 4]);
  const h = makeLoaderHarness(canonical, body);
  h.fs.failWrites = true;
  await withLoaderFetch(h.fetchStub, async () => {
    const proc = h.newProcess();
    await proc._prefetchClosure(canonical); // the failed write is not a load failure
    assert.equal(h.fs.hasFile(canonical), false); // the entry is memory-only
    assert.deepEqual(proc._libraryLocal(canonical).bodyBytes, body);
  });
});

test('loader cache: a memory hit retries the write-back and evicts on success', async () => {
  const canonical = '/sysroot/libmem-d.tinyc.js';
  const h = makeLoaderHarness(canonical, new Uint8Array([4, 2]));
  await withLoaderFetch(h.fetchStub, async () => {
    h.fs.failWrites = true;
    await h.newProcess()._prefetchClosure(canonical);
    assert.equal(h.fetched.length, 1);
    assert.equal(h.fs.hasFile(canonical), false);
    h.fs.failWrites = false; // writes recover
    await h.newProcess()._prefetchClosure(canonical); // memory hit + retry
    assert.equal(h.fetched.length, 1); // served from memory
    assert.equal(h.fs.hasFile(canonical), true); // the retry landed it
    h.fs.removeFile(canonical); // the sysroot copy is deleted
    await h.newProcess()._prefetchClosure(canonical);
    assert.equal(h.fetched.length, 2); // memory was evicted: fetched again
  });
});

test('loader cache: a memory hit whose retry write still fails keeps the entry', async () => {
  const canonical = '/sysroot/libmem-e.tinyc.js';
  const h = makeLoaderHarness(canonical, new Uint8Array([6, 6, 6]));
  h.fs.failWrites = true;
  await withLoaderFetch(h.fetchStub, async () => {
    await h.newProcess()._prefetchClosure(canonical);
    await h.newProcess()._prefetchClosure(canonical); // hit, retry fails, kept
    await h.newProcess()._prefetchClosure(canonical); // hit again
    assert.equal(h.fetched.length, 1);
    assert.equal(h.fs.hasFile(canonical), false);
  });
});

// ---------------------------------------------------------------------
// dylink name resolution (search_dirs): needed records names
// only; a name resolves through the declaring manifest's
// search_dirs with staged name forms — first among the modules
// already loaded, by file name, then on disk — and retrieval
// happens only when nothing is local. The units below carry a
// minimal hand-built wasm body: no imports; the exports are
// the dylink init/fini hooks (init returns 0) and, for a main
// module, a main returning 42 — so loads and runs are real.
// ---------------------------------------------------------------------

/** A minimal loadable dylink body (see the section comment). */
function synthUnitBody(withMain) {
  const bytes = [
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
    // type section: type0 ()->(), type1 ()->i32, type2 (i32)->i32
    0x01, 0x0d, 0x03, 0x60, 0x00, 0x00, 0x60, 0x00, 0x01, 0x7f,
    0x60, 0x01, 0x7f, 0x01, 0x7f,
    // function section: init=type2, fini=type0, main=type1
    ...(withMain
      ? [0x03, 0x04, 0x03, 0x02, 0x00, 0x01]
      : [0x03, 0x03, 0x02, 0x02, 0x00]),
  ];
  const name = (s) => [s.length, ...[...s].map((c) => c.charCodeAt(0))];
  const exportsList = [
    ...name('__tinyc_dylink_init'), 0x00, 0x00,
    ...name('__tinyc_dylink_fini'), 0x00, 0x01,
    ...(withMain ? [...name('main'), 0x00, 0x02] : []),
  ];
  const exportPayload = [withMain ? 3 : 2, ...exportsList];
  bytes.push(0x07, exportPayload.length, ...exportPayload);
  const initBody = [0x04, 0x00, 0x41, 0x00, 0x0b]; // return 0
  const emptyBody = [0x02, 0x00, 0x0b];
  const mainBody = [0x04, 0x00, 0x41, 0x2a, 0x0b]; // return 42
  const codePayload = withMain
    ? [0x03, ...initBody, ...emptyBody, ...mainBody]
    : [0x02, ...initBody, ...emptyBody];
  bytes.push(0x0a, codePayload.length, ...codePayload);
  return new Uint8Array(bytes);
}

/** A unit manifest in the current format over a synth body. */
function synthManifest(withMain, extra = {}) {
  return {
    ...unitManifest(synthUnitBody(withMain)),
    flavor: 2, mem_size: 16, bss_off: 16,
    ...extra,
  };
}

function makeSearchHarness() {
  const files = new Map();
  const fs = {
    hasFile: (p) => files.has(p),
    readFile: (p) => files.get(p) ?? null,
    addFileSync: (p, content) => {
      files.set(p, typeof content === 'string'
        ? new TextEncoder().encode(content) : content);
      return p;
    },
    removeFile: (p) => files.delete(p),
  };
  const tinyc = { fs };
  const newProcess = () => new TinycProcess({
    tinyc, baseUrl: 'https://libs.example.test/', transport: 'fetch',
  });
  const place = (canonical, manifest) => {
    files.set(canonical,
      new TextEncoder().encode(unitEnvelopeText(canonical, manifest)));
  };
  const unitBytes = (canonical, manifest) =>
    new TextEncoder().encode(unitEnvelopeText(canonical, manifest));
  return { files, fs, newProcess, place, unitBytes };
}

const DEFAULT_DIRS = ['$ORIGIN', 'lib', '.'];
const loadedPaths = (proc) => [...proc._modules.keys()];

/** Run a synth main module placed at /app/main.tinyc.js.
 *  The synth body is a library-form unit (flavor 2), so the
 *  manifest carries the dual bit: under the identity rules a
 *  flavor-2 unit may be entered as a program only with a
 *  dual identity (see the identity gate tests). */
function runSynthMain(h, { needed = [], searchDirs } = {}) {
  const proc = h.newProcess();
  const manifest = synthManifest(true, {
    dual: 1,
    needed,
    ...(searchDirs !== undefined ? { search_dirs: searchDirs } : {}),
  });
  const result = proc.runMainModule(
    h.unitBytes('/app/main.tinyc.js', manifest),
    { path: '/app/main.tinyc.js' });
  return { proc, result };
}

test('search: a needed name is found in the declaring module\'s own directory ($ORIGIN)', () => {
  const h = makeSearchHarness();
  h.place('/app/libside.tinyc.js', synthManifest(false));
  const { proc, result } = runSynthMain(h, {
    needed: ['libside.tinyc.js'], searchDirs: DEFAULT_DIRS,
  });
  assert.equal(result.exitCode, 42);
  assert.ok(loadedPaths(proc).includes('/app/libside.tinyc.js'));
});

test('search: a needed name is found in the sysroot lib directory', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/libside.tinyc.js', synthManifest(false));
  const { proc, result } = runSynthMain(h, {
    needed: ['libside.tinyc.js'], searchDirs: DEFAULT_DIRS,
  });
  assert.equal(result.exitCode, 42);
  assert.ok(loadedPaths(proc).includes('/sysroot/lib/libside.tinyc.js'));
});

test('search: a needed name is found at the sysroot root (the "." entry)', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/libside.tinyc.js', synthManifest(false));
  const { proc, result } = runSynthMain(h, {
    needed: ['libside.tinyc.js'], searchDirs: DEFAULT_DIRS,
  });
  assert.equal(result.exitCode, 42);
  assert.ok(loadedPaths(proc).includes('/sysroot/libside.tinyc.js'));
});

test('search: a needed name found nowhere locally is retrieved under the same layout, in candidate order', async () => {
  const h = makeSearchHarness();
  const served = new Map([
    ['/sysroot/libside.tinyc.js', synthManifest(false)],
  ]);
  const fetched = [];
  const stub = async (url) => {
    fetched.push(String(url));
    const canonical =
      `/sysroot/${String(url).slice('https://libs.example.test/'.length)}`;
    const manifest = served.get(canonical);
    if (!manifest) return { ok: false, status: 404, text: async () => '' };
    return {
      ok: true, status: 200,
      text: async () => unitEnvelopeText(canonical, manifest),
    };
  };
  await withLoaderFetch(stub, async () => {
    const proc = h.newProcess();
    const mainManifest = synthManifest(true, {
      dual: 1,
      needed: ['libside.tinyc.js'], search_dirs: DEFAULT_DIRS,
    });
    h.place('/app/main.tinyc.js', mainManifest);
    await proc._prefetchClosure('/app/main.tinyc.js');
    const result = proc.runMainModule(
      h.unitBytes('/app/main.tinyc.js', mainManifest),
      { path: '/app/main.tinyc.js' });
    assert.equal(result.exitCode, 42);
    assert.deepEqual(fetched, [
      'https://libs.example.test/app/libside.tinyc.js',
      'https://libs.example.test/lib/libside.tinyc.js',
      'https://libs.example.test/libside.tinyc.js',
    ]);
    assert.ok(loadedPaths(proc).includes('/sysroot/libside.tinyc.js'));
    assert.ok(h.fs.hasFile('/sysroot/libside.tinyc.js')); // written back
  });
});

test('search: editing search_dirs in the manifest changes what is found', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/libside.tinyc.js', synthManifest(false));
  const ok = runSynthMain(h, {
    needed: ['libside.tinyc.js'], searchDirs: DEFAULT_DIRS,
  });
  assert.equal(ok.result.exitCode, 42);
  // The same unit with 'lib' edited out of its manifest's
  // search_dirs no longer finds the library there.
  assert.throws(
    () => runSynthMain(h, {
      needed: ['libside.tinyc.js'], searchDirs: ['$ORIGIN', '.'],
    }),
    /needed library "libside\.tinyc\.js" is not present locally \(searched: \/app\/libside\.tinyc\.js, \/sysroot\/libside\.tinyc\.js;/);
});

test('search: the search_dirs order decides between same-named units in different directories', () => {
  const h = makeSearchHarness();
  h.place('/app/libside.tinyc.js', synthManifest(false));
  h.place('/sysroot/lib/libside.tinyc.js', synthManifest(false));
  const a = runSynthMain(h, {
    needed: ['libside.tinyc.js'], searchDirs: ['$ORIGIN', 'lib', '.'],
  });
  assert.ok(loadedPaths(a.proc).includes('/app/libside.tinyc.js'));
  assert.ok(!loadedPaths(a.proc).includes('/sysroot/lib/libside.tinyc.js'));
  const b = runSynthMain(h, {
    needed: ['libside.tinyc.js'], searchDirs: ['lib', '$ORIGIN', '.'],
  });
  assert.ok(loadedPaths(b.proc).includes('/sysroot/lib/libside.tinyc.js'));
  assert.ok(!loadedPaths(b.proc).includes('/app/libside.tinyc.js'));
});

test('search: the name as spelled is tried through every directory before any completion', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/side', synthManifest(false)); // original form, last directory
  h.place('/app/libside.tinyc.js', synthManifest(false)); // completed form, first directory
  const { proc, result } = runSynthMain(h, {
    needed: ['side'], searchDirs: DEFAULT_DIRS,
  });
  assert.equal(result.exitCode, 42);
  assert.ok(loadedPaths(proc).includes('/sysroot/side'));
  assert.ok(!loadedPaths(proc).includes('/app/libside.tinyc.js'));
});

test('search: the extension completion is tried through every directory before the lib prefix', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/side.tinyc.js', synthManifest(false)); // stage 2, last directory
  h.place('/sysroot/lib/libside.tinyc.js', synthManifest(false)); // stage 3, earlier directory
  const proc = h.newProcess();
  assert.ok(proc.dlopen('side') > 0);
  assert.ok(loadedPaths(proc).includes('/sysroot/side.tinyc.js'));
  assert.ok(!loadedPaths(proc).includes('/sysroot/lib/libside.tinyc.js'));
});

test('search: a name already carrying the lib prefix gains only the extension', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/libside.tinyc.js', synthManifest(false));
  const proc = h.newProcess();
  assert.ok(proc.dlopen('libside') > 0);
  assert.ok(loadedPaths(proc).includes('/sysroot/lib/libside.tinyc.js'));
  // The prefix is never doubled: with only a liblib* unit
  // present, the same request finds nothing.
  const h2 = makeSearchHarness();
  h2.place('/sysroot/lib/liblibside.tinyc.js', synthManifest(false));
  assert.throws(() => h2.newProcess().dlopen('libside'),
    /is not present locally/);
});

test('search: dlopen takes the full name and the short name; needed takes the short name', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/libside.tinyc.js', synthManifest(false));
  assert.ok(h.newProcess().dlopen('libside.tinyc.js') > 0);
  assert.ok(h.newProcess().dlopen('side') > 0);
  const { result } = runSynthMain(h, {
    needed: ['side'], searchDirs: DEFAULT_DIRS,
  });
  assert.equal(result.exitCode, 42);
});

test('search: dlopen rejects a path spelling by name', () => {
  const proc = makeSearchHarness().newProcess();
  assert.throws(() => proc.dlopen('/sysroot/lib/libside.tinyc.js'),
    /dlopen takes a library name, not a path/);
  assert.throws(() => proc.dlopen('lib/libside.tinyc.js'),
    /dlopen takes a library name, not a path/);
});

test('search: an old-format manifest whose needed entry is an absolute path still loads', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/libside.tinyc.js', synthManifest(false));
  const { result } = runSynthMain(h, {
    needed: ['/sysroot/lib/libside.tinyc.js'],
  });
  assert.equal(result.exitCode, 42);
});

test('search: an old-format manifest whose needed entry is a relative path resolves against its own directory', () => {
  const h = makeSearchHarness();
  h.place('/app/sub/libside.tinyc.js', synthManifest(false));
  const { proc, result } = runSynthMain(h, {
    needed: ['sub/libside.tinyc.js'],
  });
  assert.equal(result.exitCode, 42);
  assert.ok(loadedPaths(proc).includes('/app/sub/libside.tinyc.js'));
});

test('search: a manifest without search_dirs resolves with the toolchain default', () => {
  const h = makeSearchHarness();
  h.place('/sysroot/libside.tinyc.js', synthManifest(false));
  const { result } = runSynthMain(h, { needed: ['libside.tinyc.js'] });
  assert.equal(result.exitCode, 42);
});

test('search: a module loaded from outside the search directories is found by name', async () => {
  const h = makeSearchHarness();
  h.place('/elsewhere/libside.tinyc.js', synthManifest(false));
  h.place('/sysroot/lib/libside.tinyc.js', synthManifest(false));
  const proc = h.newProcess();
  const placed = await proc.loadModule('/elsewhere/libside.tinyc.js');
  assert.ok(placed > 0);
  // The short name reaches the loaded module by name before
  // the disk copy of the completed form is even considered.
  assert.equal(proc.dlopen('side'), placed);
  assert.equal(proc.moduleHandle('side'), placed);
  assert.ok(!loadedPaths(proc).includes('/sysroot/lib/libside.tinyc.js'));
});

test('search: an earlier name form found loaded beats a later form found on disk', async () => {
  const h = makeSearchHarness();
  h.place('/elsewhere/side', synthManifest(false));
  h.place('/sysroot/lib/libside.tinyc.js', synthManifest(false));
  const proc = h.newProcess();
  const placed = await proc.loadModule('/elsewhere/side');
  assert.equal(proc.dlopen('side'), placed);
  assert.ok(!loadedPaths(proc).includes('/sysroot/lib/libside.tinyc.js'));
});

test('search: a needed short name binds a module already loaded from outside the search directories', async () => {
  const h = makeSearchHarness();
  h.place('/elsewhere/libside.tinyc.js', synthManifest(false));
  h.place('/app/main.tinyc.js', synthManifest(true, {
    needed: ['side'], search_dirs: DEFAULT_DIRS,
  }));
  const proc = h.newProcess();
  const placed = await proc.loadModule('/elsewhere/libside.tinyc.js');
  await proc.loadModule('/app/main.tinyc.js');
  assert.equal(proc.moduleHandle('libside.tinyc.js'), placed);
  assert.ok(loadedPaths(proc).includes('/app/main.tinyc.js'));
});

// ---------------------------------------------------------------------
// js-kind and mixed-kind units: the manifest carries a "js"
// payload (base64 source + its SHA-256) beside the wasm body
// fields; each export declares its origin, and the loader
// evaluates the source and binds the declared functions into
// the same module record as any wasm exports.
// ---------------------------------------------------------------------

/** A js-kind (or mixed) manifest over a JS source text. */
function jsManifest(source, exports, extra = {}) {
  const bytes = new TextEncoder().encode(source);
  return {
    version: 1,
    kind: 'js',
    flavor: 0,
    js: Buffer.from(bytes).toString('base64'),
    js_hash: createHash('sha256').update(bytes).digest('hex'),
    mem_size: 0,
    mem_align: 16,
    bss_off: 0,
    bss_size: 0,
    table_size: exports.length,
    needed: [],
    search_dirs: DEFAULT_DIRS,
    data_got_func: [],
    exports,
    ...extra,
  };
}

const JS_ANSWER_EXPORT = {
  name: 'js_answer', kind: 0, value: 0, origin: 'js',
  sig: { params: ['i32'], results: ['i32'] },
};

test('js-kind: a js unit loads and its export runs', async () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/libanswer.tinyc.js', jsManifest(
    'module.exports = { js_answer: (ctx, x) => x + 1 };',
    [JS_ANSWER_EXPORT]));
  const proc = h.newProcess();
  await proc.loadModule('libanswer.tinyc.js');
  const rec = proc._modules.get('/sysroot/lib/libanswer.tinyc.js');
  assert.ok(rec, 'module record exists');
  assert.equal(rec.instance.exports.js_answer(41), 42);
});

test('js-kind: the same export from both origins is a duplicate definition', async () => {
  const h = makeSearchHarness();
  const source = 'module.exports = { __tinyc_dylink_init: (ctx) => 0 };';
  const manifest = synthManifest(false, {
    kind: 'mixed',
    js: Buffer.from(source, 'utf8').toString('base64'),
    js_hash: createHash('sha256').update(source, 'utf8').digest('hex'),
    table_size: 3,
    exports: [
      { name: '__tinyc_dylink_init', kind: 0, value: 0 },
      { name: '__tinyc_dylink_fini', kind: 0, value: 1 },
      {
        name: '__tinyc_dylink_init', kind: 0, value: 2, origin: 'js',
        sig: { params: [], results: ['i32'] },
      },
    ],
  });
  h.place('/sysroot/lib/libdupe.tinyc.js', manifest);
  const proc = h.newProcess();
  await assert.rejects(proc.loadModule('libdupe.tinyc.js'), (err) => {
    assert.match(err.message, /__tinyc_dylink_init/);
    assert.match(err.message, /defined twice/);
    return true;
  });
});

test('js-kind: a declared js export the source does not provide fails the load by name', async () => {
  const h = makeSearchHarness();
  h.place('/sysroot/lib/libmissing.tinyc.js', jsManifest(
    'module.exports = { something_else: (ctx) => 0 };',
    [JS_ANSWER_EXPORT]));
  const proc = h.newProcess();
  await assert.rejects(proc.loadModule('libmissing.tinyc.js'), (err) => {
    assert.match(err.message, /libmissing/);
    assert.match(err.message, /js_answer/);
    assert.match(err.message, /does not provide/);
    return true;
  });
});

test('js-kind: a js export without a signature is an invalid manifest', async () => {
  const h = makeSearchHarness();
  const { sig, ...noSig } = JS_ANSWER_EXPORT;
  h.place('/sysroot/lib/libnosig.tinyc.js', jsManifest(
    'module.exports = { js_answer: (ctx, x) => x };', [noSig]));
  const proc = h.newProcess();
  await assert.rejects(proc.loadModule('libnosig.tinyc.js'), (err) => {
    assert.match(err.message, /js_answer/);
    assert.match(err.message, /signature/);
    return true;
  });
});

test('js-kind: a tampered js payload fails its hash check', async () => {
  const h = makeSearchHarness();
  const manifest = jsManifest(
    'module.exports = { js_answer: (ctx, x) => x + 1 };',
    [JS_ANSWER_EXPORT]);
  manifest.js_hash = '0'.repeat(64);
  h.place('/sysroot/lib/libtampered.tinyc.js', manifest);
  const proc = h.newProcess();
  await assert.rejects(proc.loadModule('libtampered.tinyc.js'), (err) => {
    assert.match(err.message, /SHA-256 hash/);
    return true;
  });
});

test('mixed-kind: wasm and js exports share one module record', async () => {
  const h = makeSearchHarness();
  const manifest = synthManifest(false, {
    kind: 'mixed',
    js: Buffer.from('module.exports = { js_extra: (ctx) => 7 };', 'utf8')
      .toString('base64'),
    js_hash: createHash('sha256')
      .update('module.exports = { js_extra: (ctx) => 7 };', 'utf8')
      .digest('hex'),
    table_size: 3,
    exports: [
      { name: '__tinyc_dylink_init', kind: 0, value: 0 },
      { name: '__tinyc_dylink_fini', kind: 0, value: 1 },
      {
        name: 'js_extra', kind: 0, value: 2, origin: 'js',
        sig: { params: [], results: ['i32'] },
      },
    ],
  });
  h.place('/sysroot/lib/libmixed.tinyc.js', manifest);
  const proc = h.newProcess();
  await proc.loadModule('libmixed.tinyc.js');
  const rec = proc._modules.get('/sysroot/lib/libmixed.tinyc.js');
  assert.ok(rec, 'module record exists');
  assert.equal(typeof rec.instance.exports.__tinyc_dylink_init, 'function');
  assert.equal(rec.instance.exports.js_extra(), 7);
});

// ---------------------------------------------------------------------
// Shared file resolution (withFileResolution): the one read
// rule — local store first, then the memory cache, then a
// retrieval from the base directory (the base is the file
// space's root), with the retrieved bytes written back into
// the store; a failed write-back leaves the bytes in memory
// instead. These tests pin the rule at the shared entry the
// guest stdio paths resolve through.
// ---------------------------------------------------------------------

const resEnc = new TextEncoder();
const resDec = new TextDecoder();

/** A Map-backed backing store whose next N writes can be
 *  made to throw, for the write-back-failure branches. */
function resolutionStore() {
  const files = new Map();
  const store = {
    files,
    failNextWrites: 0,
    read: (p) => (files.has(p) ? files.get(p) : null),
    write: (p, bytes) => {
      if (store.failNextWrites > 0) {
        store.failNextWrites--;
        throw new Error('store write failed (injected)');
      }
      files.set(p, bytes.slice());
    },
    remove: (p) => files.delete(p),
    list: (p) => {
      const prefix = p === '/' ? '/' : p + '/';
      return [...files.keys()].filter((k) => k.startsWith(prefix));
    },
  };
  return store;
}

/** A local HTTP server counting hits per URL path, serving
 *  one file under /sub/ and 404ing everything else. */
async function resolutionServer() {
  const hits = new Map();
  const server = http.createServer((req, res) => {
    hits.set(req.url, (hits.get(req.url) ?? 0) + 1);
    if (req.url === '/sub/data.txt') {
      res.writeHead(200, { 'content-type': 'text/plain' });
      res.end('resolved over http');
    } else {
      res.writeHead(404);
      res.end('no such file');
    }
  });
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  return {
    hits,
    base: `http://127.0.0.1:${server.address().port}/sub/`,
    close: () => server.close(),
  };
}

test('file resolution: a local file is read locally, with no retrieval', async () => {
  const srv = await resolutionServer();
  try {
    const store = resolutionStore();
    store.write('/data.txt', resEnc.encode('local content'));
    const fs = withFileResolution(store, { baseHref: srv.base });
    assert.equal(resDec.decode(fs.read('/data.txt')), 'local content');
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'local content');
    assert.equal(srv.hits.size, 0);
  } finally {
    srv.close();
  }
});

test('file resolution: a miss retrieves from the base directory and writes back', async () => {
  const srv = await resolutionServer();
  try {
    const store = resolutionStore();
    const fs = withFileResolution(store, { baseHref: srv.base });
    assert.equal(fs.read('/data.txt'), null);
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'resolved over http');
    assert.equal(srv.hits.get('/sub/data.txt'), 1);
    // Written back: the store holds it now, and a second
    // resolution — async or sync — stays local.
    assert.equal(resDec.decode(store.read('/data.txt')),
      'resolved over http');
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'resolved over http');
    assert.equal(resDec.decode(fs.read('/data.txt')),
      'resolved over http');
    assert.equal(srv.hits.get('/sub/data.txt'), 1);
  } finally {
    srv.close();
  }
});

test('file resolution: a 404 is a miss, never content', async () => {
  const srv = await resolutionServer();
  try {
    const store = resolutionStore();
    const fs = withFileResolution(store, { baseHref: srv.base });
    assert.equal(await fs.readAsync('/absent.txt'), null);
    assert.equal(srv.hits.get('/sub/absent.txt'), 1);
    assert.equal(store.read('/absent.txt'), null);
    assert.equal(fs.read('/absent.txt'), null);
  } finally {
    srv.close();
  }
});

test('file resolution: a failed write-back keeps the bytes in memory', async () => {
  const srv = await resolutionServer();
  try {
    const store = resolutionStore();
    store.failNextWrites = 1;
    const fs = withFileResolution(store, { baseHref: srv.base });
    // The retrieval itself succeeds despite the failed
    // write-back...
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'resolved over http');
    assert.equal(store.read('/data.txt'), null);
    // ...and the memory cache serves later reads, sync and
    // async, before any further network leg.
    assert.equal(resDec.decode(fs.read('/data.txt')),
      'resolved over http');
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'resolved over http');
    assert.equal(srv.hits.get('/sub/data.txt'), 1);
  } finally {
    srv.close();
  }
});

test('file resolution: a successful write-back leaves nothing in memory', async () => {
  const srv = await resolutionServer();
  try {
    const store = resolutionStore();
    const fs = withFileResolution(store, { baseHref: srv.base });
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'resolved over http');
    assert.equal(srv.hits.get('/sub/data.txt'), 1);
    // Drop the store's copy directly: with no memory copy
    // kept, the read misses again and re-retrieves.
    store.files.delete('/data.txt');
    assert.equal(fs.read('/data.txt'), null);
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'resolved over http');
    assert.equal(srv.hits.get('/sub/data.txt'), 2);
  } finally {
    srv.close();
  }
});

test('file resolution: writes and removals drop the memory copy', async () => {
  const srv = await resolutionServer();
  try {
    const store = resolutionStore();
    const fs = withFileResolution(store, { baseHref: srv.base });
    store.failNextWrites = 1;
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'resolved over http');
    // A guest write replaces the entry outright; the memory
    // copy of the retrieved bytes must not shadow it, nor
    // resurface when the store entry goes away.
    fs.write('/data.txt', resEnc.encode('guest written'));
    assert.equal(resDec.decode(fs.read('/data.txt')), 'guest written');
    store.files.delete('/data.txt');
    assert.equal(fs.read('/data.txt'), null);
    // Same for a removal after another memory-cached read.
    store.failNextWrites = 1;
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'resolved over http');
    assert.equal(resDec.decode(fs.read('/data.txt')),
      'resolved over http');
    fs.remove('/data.txt');
    assert.equal(fs.read('/data.txt'), null);
  } finally {
    srv.close();
  }
});

test('file resolution: a file: base reads the script registry slot', async () => {
  const store = resolutionStore();
  const fs = withFileResolution(store, { baseHref: 'file:///page/' });
  globalThis.__TINYC_FILE_REGISTRY__ = {
    '/rt.js': Buffer.from('script-carried bytes').toString('base64'),
  };
  try {
    assert.equal(resDec.decode(await fs.readAsync('/rt.js')),
      'script-carried bytes');
    // The retrieved bytes are written back like any other
    // channel's.
    assert.equal(resDec.decode(store.read('/rt.js')),
      'script-carried bytes');
    // No registration under the path: a miss (Node has no
    // document to inject a script into, and an unregistered
    // file: payload is not content).
    assert.equal(await fs.readAsync('/unregistered.js'), null);
  } finally {
    delete globalThis.__TINYC_FILE_REGISTRY__;
  }
});

test('file resolution: a null base selects the default chain — no option turns the network leg off', async () => {
  const store = resolutionStore();
  globalThis.__TINYC_FILE_REGISTRY__ = {
    '/data.txt': Buffer.from('default-chain bytes').toString('base64'),
  };
  try {
    // The default chain in this context ends at a file: base
    // (this module's own directory), whose leg reads the
    // script registry — so a null base retrieves exactly as
    // an omitted one does, and what it lands is visible to
    // every later read of the store.
    const fs = withFileResolution(store, { baseHref: null });
    assert.equal(resDec.decode(await fs.readAsync('/data.txt')),
      'default-chain bytes');
    assert.equal(resDec.decode(fs.read('/data.txt')),
      'default-chain bytes');
    const fsOmitted = withFileResolution(store, {});
    assert.equal(resDec.decode(fsOmitted.read('/data.txt')),
      'default-chain bytes');
  } finally {
    delete globalThis.__TINYC_FILE_REGISTRY__;
  }
});

test('file resolution: wrappers over one store share one resolution state', async () => {
  const srv = await resolutionServer();
  try {
    const store = resolutionStore();
    store.failNextWrites = 1;
    const first = withFileResolution(store, { baseHref: srv.base });
    assert.equal(resDec.decode(await first.readAsync('/data.txt')),
      'resolved over http');
    assert.equal(srv.hits.get('/sub/data.txt'), 1);
    // The write-back failed, so the bytes live in the
    // resolution's memory cache — which a second wrapper
    // over the same store shares: its synchronous read (the
    // read a synchronous run surface performs) sees them,
    // and its readAsync retrieves nothing again. One store
    // is one resolution, whichever surface reads it.
    const second = withFileResolution(store, { baseHref: srv.base });
    assert.equal(resDec.decode(second.read('/data.txt')),
      'resolved over http');
    assert.equal(resDec.decode(await second.readAsync('/data.txt')),
      'resolved over http');
    assert.equal(srv.hits.get('/sub/data.txt'), 1);
  } finally {
    srv.close();
  }
});

test('file-open imports: the one predicate names env.fopen and the WASI path_open', () => {
  assert.equal(isFileOpenImport('env', 'fopen'), true);
  assert.equal(isFileOpenImport('wasi_snapshot_preview1', 'path_open'), true);
  assert.equal(isFileOpenImport('env', 'path_open'), false);
  assert.equal(isFileOpenImport('env', 'fopen64'), false);
  assert.equal(isFileOpenImport('wasi_snapshot_preview1', 'fd_read'), false);
});

/** A minimal module importing one (module, name) function
 *  and exporting a main that returns 0; the import is never
 *  called — the module exists to carry the import into a run
 *  entry. With no import (both arguments null), a plain main
 *  module. */
function moduleImporting(moduleName, name) {
  const str = (s) => [s.length,
    ...[...s].map((c) => c.charCodeAt(0))];
  const section = (id, payload) => [id, payload.length, ...payload];
  const parts = [0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00];
  if (moduleName === null) {
    parts.push(...section(1, [0x01, 0x60, 0x00, 0x01, 0x7f]));
    parts.push(...section(3, [0x01, 0x00]));
    parts.push(...section(7, [0x01, ...str('main'), 0x00, 0x00]));
  } else {
    parts.push(...section(1, [0x02, 0x60, 0x00, 0x01, 0x7f,
      0x60, 0x02, 0x7f, 0x7f, 0x01, 0x7f]));
    parts.push(...section(2, [0x01, ...str(moduleName),
      ...str(name), 0x00, 0x01]));
    parts.push(...section(3, [0x01, 0x00]));
    parts.push(...section(7, [0x01, ...str('main'), 0x00, 0x01]));
  }
  parts.push(...section(10, [0x01, 0x04, 0x00, 0x41, 0x00, 0x0b]));
  return new Uint8Array(parts);
}

test('standalone run path: a module importing a file-open name is refused by name', () => {
  assert.throws(
    () => runStandaloneProduct(moduleImporting('env', 'fopen')),
    /imports env\.fopen[\s\S]*only the process runtime carries/);
  assert.throws(
    () => runStandaloneProduct(
      moduleImporting('wasi_snapshot_preview1', 'path_open')),
    /imports wasi_snapshot_preview1\.path_open[\s\S]*only the process runtime carries/);
  // A module importing neither still runs on the path.
  assert.equal(runStandaloneProduct(moduleImporting(null)), 0);
});

// ---------------------------------------------------------------------
// Composition name sets: the file-layer import names the
// export walk proves a file reference with (index.mjs) are
// exactly the entries the file layers serve — each set is
// its layer's whole entry table, so a name the layers serve
// can never slip past the walk, and a name in the sets is
// always one the layer really serves.
// ---------------------------------------------------------------------

test('composition: the file-layer name sets match the layers they describe', () => {
  const fn = () => 0;
  const fileShims = createFileShims({
    u8: fn, dv: fn, readU32: fn, writeU32: fn, writeBytes: fn,
    readCString: fn, writeCStringBytes: fn, setErrno: fn,
    ERRNO: {}, malloc: fn, free: fn, rawMalloc: fn,
    fileSystem: null,
  });
  assert.deepEqual(new Set(Object.keys(fileShims.env)), FILE_LAYER_ENV_NAMES);
  const layer = createWasiFileLayer({
    store: null,
    holder: { memory: null },
    fds: new Map(),
    claimFd: () => 0,
    iovecs: fn,
    writeFdstat: fn,
    consts: {
      E: WASI_ERRNO,
      WASI_FILETYPE: {},
      WASI_FILE_RIGHTS: {},
      WASI_DIR_RIGHTS: {},
      WASI_DIR_RIGHTS_INHERITING: {},
    },
  });
  assert.deepEqual(new Set(Object.keys(layer.entries)), FILE_LAYER_WASI_NAMES);
});
