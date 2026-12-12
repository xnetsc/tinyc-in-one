'use strict';
/* tinyc - TinyC (TCC) embedded compiler for Node.js.
 *
 * Two entry styles over one dual-form native file (executable +
 * library), loaded with koffi:
 *   - runCli([...]) drives the exported tinyc_main with command-line
 *     arguments, exactly like running the tcc command.
 *   - State wraps the libtcc tcc_* API for step-by-step control.
 *
 * Compiler output goes through the TCCIO interface, per state:
 * a State carries its own IO (State#setIO), and runCli's IO is
 * installed on the states the CLI main creates for that call. With
 * no IO installed, output writes directly to the process's real
 * stdout/stderr.
 */
const fs = require('fs');
const os = require('os');
const path = require('path');
const { spawnSync } = require('child_process');
const koffi = require('koffi');
const { extractEmbeddedDylibDetailed } = require('./darwin-dylib');

const TCC_OUTPUT_MEMORY = 1;
const TCC_OUTPUT_EXE = 2;
const TCC_OUTPUT_OBJ = 3;
const TCC_OUTPUT_DLL = 4;
const TCC_OUTPUT_PREPROCESS = 5;

class TinyCError extends Error {}

/* ---------------------------------------------------------- resolution
 * Distribution model: package type x host x target. The host (OS x
 * 64-bit CPU, where TCC itself runs) selects the dual-form binary;
 * the target selects the TCC variant (one binary per target) and its
 * sysroot. Package layout, identical across ecosystems:
 *
 *   <root>/packaging-manifest.json
 *   <root>/natives/<host>/toolchain/<target>/tinyc[.exe]
 *   <root>/sysroot/<target>/lib/tcc/...   (one copy per target)
 *
 * Resolution: detect the host triple ($TINYC_HOST_TRIPLE overrides,
 * $TINYC_TRIPLE accepted as an alias; $TINYC_TARGET_TRIPLE selects a
 * cross target, defaulting to the host), look the (host, target)
 * combination up in packaging-manifest.json, and locate the variant
 * under natives/. Roots are searched in order: $TINYC_DIST, the
 * platform subpackage @xnetx/tinyc-native-<host> (optional dependency;
 * on macOS the two hosts share @xnetx/tinyc-native-apple-darwin),
 * then this package itself (single-package mode). Hosts and targets
 * are 64-bit only: a 32-bit host throws instead of falling back to
 * some other platform's files.
 *
 * Round 212: a base package bundles only the host's own-target
 * combination (the manifest marks it "included"). Every other
 * combination is marked "component": its compiler archive and the
 * target's sysroot archive are fetched on first use from the
 * component base URL recorded in the manifest's components section,
 * verified against the recorded sha256, and extracted into the
 * per-user component cache, which holds the same unified layout -
 * so a component combination resolves exactly like a bundled one,
 * with the cache root in place of the package root. The fetch runs
 * through fetch-component.js (spawnSync, no koffi) so this
 * synchronous resolution stays synchronous. $TINYC_COMPONENT_BASE_URL
 * overrides the manifest's base URL and $TINYC_COMPONENT_CACHE the
 * cache base directory; both are deployment settings (mirrors, CI),
 * not user steps. An archive already present in <cache>/downloads/
 * (a previous download, or one placed there by hand after a failed
 * fetch - the failure message says exactly where) is used the same
 * way and verified the same way.
 */
const TRIPLE_32BIT = /^(i[3-6]86|armv[0-7]|armhf|ia32)(-|$)/;

function assert64BitTriple(triple) {
  if (TRIPLE_32BIT.test(triple)) {
    throw new TinyCError(
      `tinyc: 32-bit hosts are not supported (host triple: ${triple}); ` +
      'tinyc ships 64-bit host binaries only');
  }
}

function hostTriple() {
  const override = process.env.TINYC_HOST_TRIPLE || process.env.TINYC_TRIPLE;
  if (override) {
    assert64BitTriple(override);
    return override;
  }
  const { platform, arch } = process;
  if (arch === 'ia32' || arch === 'arm') {
    throw new TinyCError(`tinyc: 32-bit hosts are not supported (arch: ${arch})`);
  }
  if (platform === 'linux') {
    if (arch === 'x64') return 'x86_64-linux-gnu';
    if (arch === 'arm64') return 'aarch64-linux-gnu';
    if (arch === 'riscv64') return 'riscv64-linux-gnu';
  } else if (platform === 'win32' && arch === 'x64') {
    return 'x86_64-w64-mingw32';
  } else if (platform === 'darwin' && arch === 'arm64') {
    return 'arm64-apple-darwin';
  } else if (platform === 'darwin' && arch === 'x64') {
    return 'x86_64-apple-darwin';
  }
  throw new TinyCError(`tinyc: unsupported host platform ${platform}/${arch}`);
}

function targetTriple() {
  const target = process.env.TINYC_TARGET_TRIPLE || hostTriple();
  assert64BitTriple(target);
  return target;
}

/* Platform subpackage name for a host triple. The two macOS hosts
 * share one subpackage, @xnetx/tinyc-native-apple-darwin (os darwin,
 * cpu arm64+x64 - npm picks it for either arch); every other host
 * has its own @xnetx/tinyc-native-<host-triple>. The old per-arch
 * darwin subpackages (@xnetx/tinyc-native-arm64-apple-darwin and
 * @xnetx/tinyc-native-x86_64-apple-darwin) are no longer published. */
function subpackageName(host) {
  if (host === 'arm64-apple-darwin' || host === 'x86_64-apple-darwin') {
    return '@xnetx/tinyc-native-apple-darwin';
  }
  return `@xnetx/tinyc-native-${host}`;
}

function packageRoots() {
  const roots = [];
  if (process.env.TINYC_DIST) roots.push(process.env.TINYC_DIST);
  try {
    const pkgJson = require.resolve(`${subpackageName(hostTriple())}/package.json`);
    roots.push(path.dirname(pkgJson));
  } catch { /* subpackage not installed: single-package mode */ }
  roots.push(__dirname);
  return roots;
}

/* Per-user component cache root for one distribution version:
 * $TINYC_COMPONENT_CACHE/<version>, else the OS cache base
 * ($XDG_CACHE_HOME or ~/.cache on Linux, ~/Library/Caches on
 * macOS, %LOCALAPPDATA% on Windows) under tinyc/<version>. The
 * root holds the unified layout (natives/, sysroot/) plus
 * downloads/ (component archives) and .components/ (markers). */
function componentCacheRoot(version) {
  if (process.env.TINYC_COMPONENT_CACHE) {
    return path.join(process.env.TINYC_COMPONENT_CACHE, version);
  }
  let base;
  if (process.platform === 'darwin') {
    base = path.join(os.homedir(), 'Library', 'Caches');
  } else if (process.platform === 'win32') {
    base = process.env.LOCALAPPDATA
      || path.join(os.homedir(), 'AppData', 'Local');
  } else {
    base = process.env.XDG_CACHE_HOME || path.join(os.homedir(), '.cache');
  }
  return path.join(base, 'tinyc', version);
}

/* A component counts as present only when its marker records the
 * manifest's sha256 and the payload the caller checks for is in
 * place; the marker is written last by the fetch helper, so an
 * interrupted fetch never looks complete. */
function componentPresent(cacheRoot, item, payloadExists) {
  try {
    const marker = JSON.parse(fs.readFileSync(
      path.join(cacheRoot, '.components', `${item.name}.json`), 'utf8'));
    if (marker.sha256 !== item.sha256) return false;
  } catch { return false; }
  return payloadExists();
}

function fetchComponent(manifest, item, cacheRoot) {
  const baseUrl = process.env.TINYC_COMPONENT_BASE_URL
    || manifest.components.baseUrl;
  const script = path.join(__dirname, 'fetch-component.js');
  const r = spawnSync(process.execPath, [script,
    '--name', item.name, '--file', item.file, '--sha256', item.sha256,
    '--base-url', baseUrl, '--cache', cacheRoot], { encoding: 'utf8' });
  let result = null;
  try {
    result = JSON.parse((r.stdout || '').trim().split('\n').pop());
  } catch { /* fall through to the error below */ }
  if (!result || !result.ok) {
    const cause = (result && result.error)
      || (r.stderr || '').trim()
      || `fetch helper exited with status ${r.status}`;
    const url = `${String(baseUrl).replace(/\/+$/, '')}/${item.file}`;
    throw new TinyCError(
      `tinyc: component ${item.name} could not be fetched automatically: ${cause}\n` +
      `To install it manually: download ${url} and place the file at ` +
      `${path.join(cacheRoot, 'downloads', item.file)}, then retry - ` +
      'the archive is verified against the sha256 recorded in the ' +
      'packaging manifest before it is used. A different download ' +
      'mirror can be configured with the TINYC_COMPONENT_BASE_URL ' +
      'deployment setting.');
  }
}

/* Make both components of a "component" combination present in the
 * cache (fetching whichever is missing) and return the cache root
 * the combination resolves against. */
function ensureComponents(manifest, c, cacheRoot) {
  const items = (manifest.components && manifest.components.items) || [];
  const compItem = items.find((i) => i.name === `comp-${c.host}-${c.target}`);
  const sysItem = items.find((i) => i.name === `sysroot-${c.target}`);
  for (const [item, payload] of [
    [compItem, () => fs.existsSync(path.join(cacheRoot, c.binary))],
    [sysItem, () => fs.existsSync(path.join(cacheRoot, c.sysroot))],
  ]) {
    if (!item) {
      throw new TinyCError(
        `tinyc: the packaging manifest's components section has no ` +
        `entry for host ${c.host} / target ${c.target}; the package ` +
        'is incomplete');
    }
    if (!componentPresent(cacheRoot, item, payload)) {
      fetchComponent(manifest, item, cacheRoot);
    }
  }
  return cacheRoot;
}

/* ------------------------------------------------------- svc image */

/* Round 213: a flat (none) target's service image is its own
 * component, fetched only when a program actually references the
 * service surface. The compiler learns that at link time and asks
 * the provider registered here (tcc_set_svc_image_provider): the
 * provider makes the svcimg component present in the cache and
 * names the image file inside it; the compiler then copies the
 * image beside the output itself. A fetch failure cannot cross
 * the callback boundary as an exception, so it is stashed here
 * and the driving call (State.outputFile / runCli) surfaces it
 * after the failed compile, in the same shape as every other
 * component fetch failure. */
let _svcFetchError = null;
let _svcProvider = null;

function takeSvcFetchError() {
  const e = _svcFetchError;
  _svcFetchError = null;
  return e;
}

function svcImageProvider(opaque, imgname) {
  try {
    const r = _resolved;
    if (!r || !r.manifest || !r.manifest.components) return null;
    const target = r.target;
    if (!target.endsWith('-none')) return null;
    // The deployment pair for the target: the peer service
    // image and its partition plan, either of which the
    // compiler may ask for by name.
    const arch = target.slice(0, -'-none'.length);
    if (imgname !== `service-${arch}-peer-none.img` &&
        imgname !== `peerplan-${arch}.bin`) return null;
    const items = r.manifest.components.items || [];
    const item = items.find((i) => i.name === `svcimg-${target}`);
    if (!item) return null;
    const cacheRoot = componentCacheRoot(r.manifest.components.version);
    const imgPath = path.join(cacheRoot, 'sysroot', target,
      'lib', 'tcc', imgname);
    if (!componentPresent(cacheRoot, item, () => fs.existsSync(imgPath))) {
      try {
        fetchComponent(r.manifest, item, cacheRoot);
      } catch (e) {
        _svcFetchError = e.message;
        return null;
      }
    }
    return fs.existsSync(imgPath) ? imgPath : null;
  } catch {
    return null;
  }
}

function installSvcImageProvider() {
  const f = _fn;
  if (!f || !f.tcc_set_svc_image_provider || _svcProvider) return;
  _svcProvider = koffi.register(svcImageProvider,
    koffi.pointer(_protos.svcImageFunc));
  f.tcc_set_svc_image_provider(null, _svcProvider);
}

let _resolved = null;

function resolveNative() {
  if (_resolved) return _resolved;
  const host = hostTriple();
  const target = targetTriple();
  const available = [];
  let sawManifest = false;
  for (const root of packageRoots()) {
    const mfPath = path.join(root, 'packaging-manifest.json');
    if (!fs.existsSync(mfPath)) continue;
    sawManifest = true;
    const manifest = JSON.parse(fs.readFileSync(mfPath, 'utf8'));
    for (const c of manifest.combinations || []) {
      available.push(`${c.host} x ${c.target}`);
      if (c.host === host && c.target === target) {
        // A "component" combination is not in this root: it
        // resolves against the component cache, fetching first
        // when the cache does not hold it yet.
        if (c.status === 'component' && !manifest.components) {
          throw new TinyCError(
            `tinyc: combination ${host} x ${target} is marked as a ` +
            'downloadable component, but the packaging manifest has ' +
            'no components section; the package is incomplete');
        }
        const effRoot = c.status === 'component'
          ? ensureComponents(manifest, c,
              componentCacheRoot(manifest.components.version))
          : root;
        _resolved = {
          host, target, root: effRoot, manifest, combo: c,
          binaryPath: path.join(effRoot, c.binary),
          sysrootDir: path.join(effRoot, c.sysroot),
          // The runtime directory ({B} base for tcc_set_lib_path)
          // comes from the manifest, staged from the target's dist
          // manifest: lib/tcc on ELF/Mach-O targets, one level up
          // (lib/tcc/win32) on PE targets, whose search paths are
          // {B}/lib and {B}/include.
          libPath: c.libPath
            ? path.join(effRoot, c.libPath)
            : path.join(effRoot, c.sysroot, 'lib', 'tcc'),
          // Output formats come from the manifest (copied verbatim
          // from the target's dist manifest); never hardcoded here.
          outputs: c.outputs ?? null,
        };
        return _resolved;
      }
    }
  }
  if (!sawManifest) {
    throw new TinyCError(
      'tinyc: packaging-manifest.json not found; the native distribution is missing ' +
      `(a registry install needs the platform subpackage ${subpackageName(host)} ` +
      'installed alongside - it is an optional dependency, so do not disable optional ' +
      'dependencies; in a repository checkout, run bundle_native.js)');
  }
  throw new TinyCError(
    `tinyc: no native build for host ${host} / target ${target} in this package; ` +
    `available combinations: ${available.join(', ') || 'none'}`);
}

function nativePath() {
  return process.env.TINYC_NATIVE || resolveNative().binaryPath;
}

function libPath() {
  return resolveNative().libPath;
}

/** Package root that provided the resolved native build. */
function distDir() {
  return resolveNative().root;
}

let _lib = null;
let _fn = null;
let _protos = null;

/* Why a lazily resolved symbol could not be resolved, kept so the
 * "not available" throws below can tell a cross combination (the
 * symbol legitimately does not exist) apart from a native binary
 * that failed to export it. CI run 46448380892 failed on the second
 * case: tcc_run_mode was missing from the macOS dual-form
 * executable while its neighbours resolved, and the bare "not
 * available" message sent the diagnosis after a host/target string
 * mismatch that did not exist. */
const _resolveErrors = {};

function load() {
  if (_lib) return _fn;
  // On macOS the loadable image is the dylib embedded in the
  // dual-form file, not the executable itself: dyld loads the
  // executable but leaves some of its exports unresolvable through
  // dlsym (tcc_run_mode; see darwin-dylib.js). Any extraction
  // failure falls back to the dual file, so this cannot break the
  // symbols that resolve today. With TINYC_DARWIN_DEBUG set, the
  // load prints which file was actually loaded and, on fallback,
  // why the extraction failed - without it the two cases are
  // indistinguishable in a consumer log.
  let libPath = nativePath();
  if (process.platform === 'darwin') {
    const d = extractEmbeddedDylibDetailed(libPath);
    if (process.env.TINYC_DARWIN_DEBUG) {
      console.error(`tinyc: darwin load: ${d.path || libPath} `
        + `(${d.extracted ? 'extracted dylib' : 'fallback to dual'}: ${d.reason})`);
    }
    libPath = d.path || libPath;
  }
  _lib = koffi.load(libPath);
  // On Windows the dual-form file is an EXE loaded as a library:
  // the loader never runs its process entry, so the image's import
  // table is bound by tinyc_init, which must run before any other
  // symbol is bound or called. Other hosts' images are fully
  // initialized by the loader and export no tinyc_init, so nothing
  // changes there.
  if (process.platform === 'win32') {
    let tinycInit = null;
    try { tinycInit = _lib.func('int tinyc_init()'); } catch { /* not exported */ }
    if (tinycInit) {
      const rc = tinycInit();
      if (rc !== 0) {
        throw new TinyCError(`tinyc: tinyc_init failed with code ${rc} in ${nativePath()}`);
      }
    }
  }
  _protos = {
    errorFunc: koffi.proto('void TccErrorFunc(void *opaque, const char *msg)'),
    svcImageFunc: koffi.proto('const char *TccSvcImageFunc(void *opaque, const char *imgname)'),
    ioWrite: koffi.proto('int TccIoWrite(void *ctx, const uint8_t *buf, size_t len)'),
    ioRead: koffi.proto('int TccIoRead(void *ctx, uint8_t *buf, size_t cap)'),
  };
  _fn = {
    tcc_new: _lib.func('void *tcc_new()'),
    tcc_delete: _lib.func('void tcc_delete(void *s)'),
    tcc_set_lib_path: _lib.func('void tcc_set_lib_path(void *s, const char *p)'),
    tcc_set_output_type: _lib.func('void tcc_set_output_type(void *s, int t)'),
    tcc_set_error_func: _lib.func('void tcc_set_error_func(void *s, void *opaque, TccErrorFunc *cb)'),
    // The service image provider (round 213) is registered once
    // per process by installSvcImageProvider below; older native
    // files without the symbol simply never ask.
    tcc_set_svc_image_provider: (() => {
      try { return _lib.func('void tcc_set_svc_image_provider(void *opaque, TccSvcImageFunc *cb)'); }
      catch { return null; }
    })(),
    tcc_set_io: _lib.func('void tcc_set_io(void *s, void *io)'),
    tcc_compile_string: _lib.func('int tcc_compile_string(void *s, const char *src)'),
    tcc_add_include_path: _lib.func('void tcc_add_include_path(void *s, const char *p)'),
    tcc_add_sysinclude_path: _lib.func('void tcc_add_sysinclude_path(void *s, const char *p)'),
    tcc_add_library_path: _lib.func('void tcc_add_library_path(void *s, const char *p)'),
    tcc_add_library: _lib.func('int tcc_add_library(void *s, const char *name)'),
    tcc_add_file: _lib.func('int tcc_add_file(void *s, const char *path)'),
    tcc_define_symbol: _lib.func('void tcc_define_symbol(void *s, const char *name, const char *value)'),
    tcc_undefine_symbol: _lib.func('void tcc_undefine_symbol(void *s, const char *name)'),
    tcc_add_symbol: _lib.func('int tcc_add_symbol(void *s, const char *name, void *val)'),
    // Cross builds (host != target) have no tcc_relocate/tcc_run:
    // relocating target code into this process is native-only.
    tcc_relocate: (() => {
      try { return _lib.func('int tcc_relocate(void *s, void *ptr)'); }
      catch (e) { _resolveErrors.tcc_relocate = e; return null; }
    })(),
    // Run modes and the image loader are native-only in the same
    // sense as tcc_run; resolve them lazily like tcc_relocate.
    tcc_run_mode: (() => {
      try { return _lib.func('int tcc_run_mode(void *s, int mode, int argc, const char **argv, void *status)'); }
      catch (e) { _resolveErrors.tcc_run_mode = e; return null; }
    })(),
    tinyc_image_load_file: (() => {
      try { return _lib.func('void *tinyc_image_load_file(const char *path)'); }
      catch { return null; }
    })(),
    tinyc_image_load_memory: (() => {
      try { return _lib.func('void *tinyc_image_load_memory(const void *data, unsigned long size, const char *name)'); }
      catch { return null; }
    })(),
    tinyc_image_run: (() => {
      try { return _lib.func('int tinyc_image_run(void *img, int mode, int argc, const char **argv, void *status)'); }
      catch { return null; }
    })(),
    tinyc_image_symbol: (() => {
      try { return _lib.func('void *tinyc_image_symbol(void *img, const char *name)'); }
      catch { return null; }
    })(),
    tinyc_image_free: (() => {
      try { return _lib.func('void tinyc_image_free(void *img)'); }
      catch { return null; }
    })(),
    tinyc_image_last_error: (() => {
      try { return _lib.func('const char *tinyc_image_last_error()'); }
      catch { return null; }
    })(),
    tcc_get_symbol: _lib.func('void *tcc_get_symbol(void *s, const char *name)'),
    tcc_output_file: _lib.func('int tcc_output_file(void *s, const char *path)'),
    tinyc_main: _lib.func('int tinyc_main(int argc, const char **argv)'),
    tinyc_main_io: _lib.func('int tinyc_main_io(int argc, const char **argv, void *io)'),
    tcc_io_buffer: _lib.func('void *tcc_io_buffer()'),
    tcc_io_buffer_merged: _lib.func('void *tcc_io_buffer_merged()'),
    tcc_io_null: _lib.func('void *tcc_io_null()'),
    tcc_io_stdio: _lib.func('void *tcc_io_stdio()'),
    tcc_io_file: _lib.func('void *tcc_io_file(const char *out, const char *err)'),
    tcc_io_fd: _lib.func('void *tcc_io_fd(int out_fd, int err_fd, int in_fd)'),
    tcc_io_callback: _lib.func('void *tcc_io_callback(TccIoWrite *wo, TccIoWrite *we, TccIoRead *ri, void *ctx)'),
    tcc_io_buffer_data: _lib.func('const char *tcc_io_buffer_data(void *io, int channel, void *len)'),
    tcc_io_buffer_clear: _lib.func('void tcc_io_buffer_clear(void *io)'),
    tcc_io_free: _lib.func('void tcc_io_free(void *io)'),
  };
  installSvcImageProvider();
  return _fn;
}

/* ------------------------------------------------------------------ IO */

class IO {
  constructor(ptr, owned = true) {
    this.ptr = ptr;
    this._owned = owned;
    this._registered = [];
  }
  close() {
    if (this.ptr && this._owned) load().tcc_io_free(this.ptr);
    this.ptr = null;
    for (const r of this._registered) koffi.unregister(r);
    this._registered = [];
  }
  static stdio() { return new IO(load().tcc_io_stdio(), false); }
  static null() { return new IO(load().tcc_io_null(), false); }
  static buffer(merged = false) {
    const f = load();
    return new IO(merged ? f.tcc_io_buffer_merged() : f.tcc_io_buffer());
  }
  static file(outPath, errPath = null) {
    const ptr = load().tcc_io_file(outPath, errPath);
    if (!ptr) throw new TinyCError('cannot open IO file: ' + outPath);
    return new IO(ptr);
  }
  static fd(outFd = -1, errFd = -1, inFd = -1) {
    return new IO(load().tcc_io_fd(outFd, errFd, inFd));
  }
  /* out/err: (chunk: Buffer) => number|void; readIn: (cap) => Buffer|null */
  static callback({ out = null, err = null, readIn = null } = {}) {
    const f = load();
    const registered = [];
    const wrapWrite = (fn) => {
      if (!fn) return null;
      const cb = (ctx, buf, len) => {
        try {
          const chunk = Buffer.from(koffi.decode(buf, koffi.array('uint8_t', Number(len))));
          const r = fn(chunk);
          return r === undefined ? Number(len) : r;
        } catch (e) { return -1; }
      };
      const reg = koffi.register(cb, koffi.pointer(_protos.ioWrite));
      registered.push(reg);
      return reg;
    };
    const wrapRead = (fn) => {
      if (!fn) return null;
      const cb = (ctx, buf, cap) => {
        try {
          const data = fn(Number(cap));
          if (!data || data.length === 0) return 0;
          const n = Math.min(data.length, Number(cap));
          koffi.encode(buf, koffi.array('uint8_t', n), data);
          return n;
        } catch (e) { return -1; }
      };
      const reg = koffi.register(cb, koffi.pointer(_protos.ioRead));
      registered.push(reg);
      return reg;
    };
    const ptr = f.tcc_io_callback(wrapWrite(out), wrapWrite(err), wrapRead(readIn), null);
    const io = new IO(ptr);
    io._registered = registered;
    return io;
  }
  _bufferBytes(channel) {
    const s = load().tcc_io_buffer_data(this.ptr, channel, null);
    return Buffer.from(s || '', 'utf8');
  }
  get out() { return this._bufferBytes(0); }
  get err() { return this._bufferBytes(1); }
  clear() { load().tcc_io_buffer_clear(this.ptr); }
}

function coerceIO(io) {
  if (io === null || io === undefined || io instanceof IO) return io || null;
  if (io === 'capture') return IO.buffer();
  if (typeof io === 'function') return IO.callback({ out: io, err: io });
  if (io && typeof io.write === 'function') {
    return IO.callback({ out: (b) => io.write(b), err: (b) => io.write(b) });
  }
  throw new TinyCError('unsupported io argument: ' + String(io));
}

/* ------------------------------------------------------------------ CLI */

function runCli(args, { io = null } = {}) {
  const f = load();
  // The binary does not sit next to its runtime in the unified layout,
  // so point TCC at the target sysroot with -B unless the caller did.
  const hasB = args.some((a) => a === '-B' || a.startsWith('-B'));
  const full = [nativePath(), ...(hasB ? [] : ['-B' + libPath()]), ...args];
  const coerced = coerceIO(io);
  _svcFetchError = null;
  const rc = !coerced
    ? f.tinyc_main(full.length, full)
    : f.tinyc_main_io(full.length, full, coerced.ptr);
  if (rc !== 0) {
    // A service image fetch may have failed inside the compile;
    // its detailed error (component, URL, manual steps) rides
    // along on stderr, next to the compiler's own diagnostic.
    const svcErr = takeSvcFetchError();
    if (svcErr) process.stderr.write(svcErr + '\n');
  }
  return rc;
}

/* Run the CLI with a merged capture buffer and return
 * [exit code, captured output]. The buffer merges stdout and
 * stderr, so the output carries the compiler diagnostics too:
 * callers asserting on the code must pass it along as the
 * assertion message, or a failure discards the only copy of
 * the diagnostic. */
function runCliCapture(args) {
  const io = IO.buffer(true);
  try {
    const code = runCli(args, { io });
    return [code, io.out];
  } finally { io.close(); }
}

/* ------------------------------------------------------------------ API */

class State {
  static _fnSeq = 0;
  constructor(outputType = TCC_OUTPUT_MEMORY, io = null) {
    const f = load();
    this._f = f;
    this._s = f.tcc_new();
    if (!this._s) throw new TinyCError('tcc_new failed');
    this.errors = [];
    this._errCb = koffi.register(
      (opaque, msg) => { this.errors.push(String(msg)); },
      koffi.pointer(_protos.errorFunc));
    f.tcc_set_error_func(this._s, null, this._errCb);
    f.tcc_set_lib_path(this._s, libPath());
    if (outputType !== null) f.tcc_set_output_type(this._s, outputType);
    this._relocated = false;
    this._io = null;
    // koffi registrations of host functions added with addSymbol;
    // the compiled code holds the bare callback pointers, so they
    // stay registered until close() unregisters them.
    this._hostSymbols = [];
    if (io !== null && io !== undefined) this.setIO(io);
  }
  /* Install an IO on this state only (an IO instance, 'capture', a
   * function, or a writable; null detaches back to stdio). All of
   * this state's compiler output that does not go through the error
   * callback - -E output, verbose traces, run stdio - is routed
   * through it; other states and runCli are unaffected. The state
   * holds the IO until setIO(null), close(), or replacement; do not
   * close the IO while it is installed. */
  setIO(io) {
    const coerced = coerceIO(io);
    this._f.tcc_set_io(this._s, coerced ? coerced.ptr : null);
    this._io = coerced;
    return this;
  }
  close() {
    if (this._s) {
      if (this._io) this._f.tcc_set_io(this._s, null);
      this._f.tcc_delete(this._s);
      this._s = null;
    }
    this._io = null;
    if (this._errCb) { koffi.unregister(this._errCb); this._errCb = null; }
    for (const r of this._hostSymbols) koffi.unregister(r);
    this._hostSymbols = [];
  }
  _check(ret, what) {
    if (ret !== 0) {
      throw new TinyCError(what + ' failed: ' + (this.errors.join('; ') || 'no diagnostics'));
    }
    return ret;
  }
  addIncludePath(p) { this._f.tcc_add_include_path(this._s, String(p)); }
  addSysincludePath(p) { this._f.tcc_add_sysinclude_path(this._s, String(p)); }
  addLibraryPath(p) { this._f.tcc_add_library_path(this._s, String(p)); }
  addLibrary(name) { return this._check(this._f.tcc_add_library(this._s, String(name)), 'addLibrary'); }
  addFile(p) { return this._check(this._f.tcc_add_file(this._s, String(p)), 'addFile'); }
  compileFile(p) { return this.addFile(p); }
  defineSymbol(name, value = '1') { this._f.tcc_define_symbol(this._s, String(name), String(value)); }
  undefineSymbol(name) { this._f.tcc_undefine_symbol(this._s, String(name)); }
  /* Register a JS function as a host function the compiled code
   * can call by name (tcc_add_symbol). The C code declares it
   * extern with a matching signature, e.g.
   * addSymbol('host_mul', (a, b) => a * b, 'int', ['int', 'int'])
   * serves `extern int host_mul(int, int);`.
   *
   * Scope: the registered pointer is a callback into this process,
   * so the symbol resolves only for in-process execution - MEMORY
   * output after relocate(), reached via function(). It is
   * meaningless in a written file: once any host symbol is
   * registered, outputFile() throws (see there). The registration
   * is held by the state until close(). */
  addSymbol(name, fn, restype, argtypes) {
    const proto = koffi.proto(
      `${restype} TinycHostFn_${name}_${State._fnSeq++}(${argtypes.join(', ')})`);
    const reg = koffi.register(fn, koffi.pointer(proto));
    try {
      this._check(this._f.tcc_add_symbol(this._s, String(name), reg), 'addSymbol');
    } catch (e) {
      koffi.unregister(reg);
      throw e;
    }
    this._hostSymbols.push(reg);
    return this;
  }
  compileString(src) { return this._check(this._f.tcc_compile_string(this._s, String(src)), 'compileString'); }
  setOutputType(t) { this._f.tcc_set_output_type(this._s, t); }
  outputFile(p) {
    if (this._hostSymbols.length > 0) {
      throw new TinyCError(
        'outputFile is not supported after addSymbol: host symbols ' +
        'are addresses in this process and resolve only for ' +
        'in-process execution (MEMORY output, relocate/run); a ' +
        'written file would bake this process\'s addresses into ' +
        'the output');
    }
    _svcFetchError = null;
    const rc = this._f.tcc_output_file(this._s, String(p));
    if (rc !== 0) {
      // When the link failed because the service image could not
      // be fetched, the fetch error (component, URL, manual
      // steps) is the actionable diagnostic; surface it instead
      // of the bare placement error.
      const svcErr = takeSvcFetchError();
      if (svcErr) throw new TinyCError(svcErr);
    }
    return this._check(rc, 'outputFile');
  }
  relocate() {
    if (!this._f.tcc_relocate) {
      const r = resolveNative();
      const cause = _resolveErrors.tcc_relocate
        ? ` (symbol resolution failed: ${_resolveErrors.tcc_relocate.message})` : '';
      throw new TinyCError(
        `tcc_relocate is not available for target ${r.target} on host ${r.host}: ` +
        'in-process relocation/run requires a native (host == target) combination; ' +
        `cross combinations compile to files (outputFile / runCli)${cause}`);
    }
    this._check(this._f.tcc_relocate(this._s, null), 'relocate');
    this._relocated = true;
  }
  getSymbol(name) {
    if (!this._relocated) this.relocate();
    const addr = this._f.tcc_get_symbol(this._s, String(name));
    if (!addr) throw new TinyCError('symbol not found: ' + name);
    return addr;
  }
  /* Return a JS callable for a compiled symbol, e.g.
   * state.function('add', 'int', ['int', 'int']) */
  function(name, restype, argtypes) {
    const addr = this.getSymbol(name);
    const proto = koffi.proto(
      `${restype} TinycFn_${name}_${State._fnSeq++}(${argtypes.join(', ')})`);
    return (...args) => koffi.call(addr, proto, ...args);
  }
  /* Run the compiled program's main with an execution mode and
   * return how it terminated: { kind: 'exited', exitCode } or
   * { kind: 'signaled', signal }.
   *
   * mode 'in-process' (the default) runs the program in this
   * process: it shares the process, and a crash takes the host
   * down with it. Mode 'subprocess' runs it in a child process
   * and reports its real termination status while this process
   * stays alive. Neither mode is a security sandbox: the child
   * runs with this process's credentials.
   *
   * On Windows, a subprocess run of a state without host symbols
   * goes through a temporary file (whatever the output type);
   * only a state that registered host symbols (addSymbol) goes
   * through mirror transfer: the relocated image is born in a
   * shared memory section and a fresh instance of the host
   * program - started with its own command line unchanged, the
   * handshake carried in an environment variable - maps it at
   * the same address, translates the host addresses it contains
   * and jumps to its entry; the fresh instance takes over when
   * it loads this library, inside tinyc_init. The transfer
   * itself refuses a host address that is not inside the image
   * or a loaded module, by name. A JS callback's registered
   * address, though, is a trampoline inside the koffi module's
   * own text - a fixed pool of stubs, each just an index into
   * this process's registration table - so it passes that
   * membership check while its target (the JS function) exists
   * only in this process and cannot be re-derived in the child.
   * The binding therefore refuses a Windows subprocess run with
   * registered host symbols itself, by name, before anything
   * runs. On POSIX the child is a fork and inherits the
   * registration; whether the callback machinery can service a
   * call there depends on the runtime (on Linux the child dies
   * on the call and the run reports it as signaled) - the run
   * reports the child's real termination either way. */
  run(args = [], mode = 'in-process') {
    if (!this._f.tcc_run_mode) {
      const r = resolveNative();
      const cause = _resolveErrors.tcc_run_mode
        ? ` (symbol resolution failed: ${_resolveErrors.tcc_run_mode.message})` : '';
      throw new TinyCError(
        `tcc_run_mode is not available for target ${r.target} on host ${r.host}: ` +
        'running requires a native (host == target) combination; ' +
        `cross combinations compile to files (outputFile / runCli)${cause}`);
    }
    const modeValue = runModeValue(mode);
    if (process.platform === 'win32' && modeValue === RUN_SUBPROCESS
        && this._hostSymbols.length > 0) {
      throw new TinyCError(
        'mirror transfer: a Windows subprocess run cannot carry ' +
        'host symbols registered with addSymbol: the registered ' +
        'address is a koffi callback trampoline, an index into ' +
        'this process\'s registration table, and a child process ' +
        'has no such registration - run in-process instead, or ' +
        'run the subprocess from a state without host symbols');
    }
    const argv = ['tinyc-run', ...args.map(String)];
    const status = Buffer.alloc(12);
    const rc = this._f.tcc_run_mode(
      this._s, modeValue, argv.length, argv, status);
    this._check(rc, 'run');
    return runStatusFrom(status);
  }
}

/* Run modes for run() and Image.run(). */
const RUN_IN_PROCESS = 0;
const RUN_SUBPROCESS = 1;

function runModeValue(mode) {
  if (mode === RUN_IN_PROCESS || mode === 'in-process' || mode === 'in_process') {
    return RUN_IN_PROCESS;
  }
  if (mode === RUN_SUBPROCESS || mode === 'subprocess' || mode === 'child') {
    return RUN_SUBPROCESS;
  }
  throw new TinyCError(
    `unknown run mode: ${mode} (use 'in-process' or 'subprocess')`);
}

/* Decode a TCCRunStatus written by the native side into the
 * 12-byte out buffer (koffi does not copy struct out-params back
 * into plain objects). */
function runStatusFrom(status) {
  const kind = status.readInt32LE(0);
  if (kind === 1) return { kind: 'signaled', signal: status.readInt32LE(8) };
  return { kind: 'exited', exitCode: status.readInt32LE(4) };
}

/* An executable image (ELF on ELF hosts, PE on Windows) loaded by
 * the user-mode loader: the image is mapped, relocated and bound
 * by the loader itself and runs without the system loader and
 * without being executed from disk. Only position-independent
 * images are supported; dependencies found next to the image are
 * loaded recursively, other dependencies come from the host
 * process. */
class Image {
  constructor(ptr) {
    this._f = load();
    this._img = ptr;
  }
  /* Run the image's entry with the given mode (see State.run)
   * and return its termination status. args excludes argv[0]. */
  run(args = [], mode = 'in-process') {
    const argv = ['tinyc-image', ...args.map(String)];
    const status = Buffer.alloc(12);
    const rc = this._f.tinyc_image_run(
      this._img, runModeValue(mode), argv.length, argv, status);
    if (rc !== 0) {
      throw new TinyCError('image run failed: ' + imageLastError(this._f));
    }
    return runStatusFrom(status);
  }
  /* Address of an exported symbol of the image, or null. */
  symbol(name) {
    return this._f.tinyc_image_symbol(this._img, String(name));
  }
  close() {
    if (this._img) {
      this._f.tinyc_image_free(this._img);
      this._img = null;
    }
  }
}

function imageLastError(f) {
  if (!f.tinyc_image_last_error) return 'loader not available';
  return String(f.tinyc_image_last_error() || 'unknown error');
}

function imageLib() {
  const f = load();
  if (!f.tinyc_image_load_file) {
    throw new TinyCError(
      'the tinyc_image loader is not available in this native build');
  }
  return f;
}

/* Load an executable image from a file with the user-mode loader. */
function loadImage(path) {
  const f = imageLib();
  const img = f.tinyc_image_load_file(String(path));
  if (!img) throw new TinyCError(`cannot load image ${path}: ` + imageLastError(f));
  return new Image(img);
}

/* Load an executable image from a Buffer with the user-mode
 * loader. name is a label used in diagnostics. */
function loadImageMemory(data, name = null) {
  const f = imageLib();
  const img = f.tinyc_image_load_memory(
    data, data.length, name === null ? null : String(name));
  if (!img) throw new TinyCError('cannot load image from memory: ' + imageLastError(f));
  return new Image(img);
}

module.exports = {
  runCli, runCliCapture, State, IO, TinyCError,
  nativePath, distDir, hostTriple, targetTriple, resolveNative, libPath,
  TCC_OUTPUT_MEMORY, TCC_OUTPUT_EXE, TCC_OUTPUT_OBJ, TCC_OUTPUT_DLL,
  TCC_OUTPUT_PREPROCESS,
  RUN_IN_PROCESS, RUN_SUBPROCESS, Image, loadImage, loadImageMemory,
};
