// The module-form execution machinery: everything in this
// package that runs compiled wasm32 modules, as opposed to
// compiling them. index.mjs (the compiler surface: loadTinyc,
// Tinyc, TinycState, the virtual FS, sysroot staging) builds
// on this module and re-exports its names, so the package's
// public and fenced surfaces are unchanged; the runnable
// product runtime (product-entry.mjs,
// product-entry-light.mjs, thread-worker-entry.mjs, bundled
// by build-product-runtime.mjs) imports this module
// directly, so a product file carries the execution
// machinery and nothing of the compiler's — in particular
// none of the sysroot manifest data (sysroot-manifests.mjs),
// which only the compiler's load paths read.

import { createDefaultShims, ShimExit } from './runtime-shims.mjs';
import {
  Scheduler, ThreadRecord, createSimPthreadShims,
  HDR_TID_COUNTER, createCoordinatorPthreadShims,
} from './threads.mjs';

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
export class TinycError extends Error {
  constructor(message, code) {
    super(message);
    this.name = 'TinycError';
    if (code !== undefined) this.code = code;
  }
}

/** Thrown when a required tcc_* / main export is not present in the
 *  loaded native module. The message always names the missing export. */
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
 *  served from the options; the fd file layer is the process's
 *  one file space (options.fileSystem — the same store contract
 *  the env shims use): fds 0-2 are the byte io, fd 3 is a preopen
 *  of the store root, and path/fd calls operate on the store's
 *  files. The file layer itself (wasi-fd-layer.mjs) joins the
 *  table only when the caller composes it by passing its
 *  factory (options.fileLayerFactory) together with the file
 *  space; without that composition the table carries no file
 *  entries at all — the standalone product form. A few entries
 *  have no facility in this host at all — sockets (the net
 *  layer serves the env ABI, not WASI socket fds), links (the
 *  store has no aliasing), signals (no delivery) — and answer
 *  NOSYS as their defined behavior; timestamps are accepted
 *  but not stored (the store keeps no metadata). */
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
  let nextFd = 4;
  // Allocate the next free descriptor for a file-layer entry
  // and register it in the shared table.
  function claimFd(entry) {
    let fd = nextFd;
    while (fds.has(fd)) fd++;
    nextFd = fd + 1;
    fds.set(fd, entry);
    return fd;
  }
  // The fd file layer (wasi-fd-layer.mjs), composed below
  // when the caller supplies its factory: its entries join
  // the table, and the fd entries here dispatch file handles
  // to its hooks. Null when no layer was composed — the
  // standalone product form, whose table has no file entries
  // at all (round 134).
  let fileHooks = null;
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
  const E = WASI_ERRNO;
  const wasi = {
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


    fd_close(fd) {
      const e = fds.get(fd);
      if (!e) return E.BADF;
      if (e.kind === 'file' && fileHooks) fileHooks.flush(e);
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
      } else if (!fileHooks || !fileHooks.fdstat(e, ptr)) {
        return E.BADF;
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



    fd_filestat_set_times(fd, _atim, _mtim, _fstflags) {
      // Accepted; the store keeps no timestamps.
      return fds.has(fd) ? E.SUCCESS : E.BADF;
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
      if (e.kind !== 'file' || !fileHooks) return E.BADF;
      const n = fileHooks.readInto(e, iovs, iovsLen, null);
      v.setUint32(nreadPtr, n, true);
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
        : whence === 1 ? e.offset : fileHooks.dataLength(e);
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
      if (e.kind !== 'file' || !fileHooks) return E.BADF;
      const n = fileHooks.writeFrom(e, iovs, iovsLen, null);
      v.setUint32(nwrittenPtr, n, true);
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
              nbytes = BigInt(Math.max(0, fileHooks.dataLength(e) - e.offset));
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

  // Compose the fd file layer when the caller supplied its
  // factory together with a file space: its entries join the
  // table (path_open and family), its asynchronous path_open
  // variant rides the same non-enumerable side channel as
  // before, and the fd entries above dispatch file handles
  // to its hooks. Without a factory the table stays file-free
  // (the standalone product form).
  if (store && typeof options.fileLayerFactory === 'function') {
    const layer = options.fileLayerFactory({
      store, holder, fds, claimFd, iovecs, writeFdstat,
      consts: {
        E, WASI_FILETYPE, WASI_FILE_RIGHTS,
        WASI_DIR_RIGHTS, WASI_DIR_RIGHTS_INHERITING,
      },
    });
    Object.assign(wasi, layer.entries);
    Object.defineProperty(wasi, 'pathOpenAsync',
      { value: layer.pathOpenAsync });
    Object.defineProperty(wasi, 'pathOpenSync',
      { value: layer.pathOpen });
    fileHooks = layer.hooks;
  }

  return wasi;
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
  // On the JSPI standalone path, the file layer's open entry
  // is supplied as its asynchronous variant (see
  // createWasiShim): a read open of a file the store does not
  // hold retrieves it through the shared file resolution
  // before the open is decided. The entry is found by
  // identity — the layer reports the synchronous function
  // its variant twins on the same side channel — so this
  // assembly names no file entry itself.
  if (options._jspiSuspend && wasi.pathOpenAsync && wasi.pathOpenSync) {
    for (const [name, fn] of Object.entries(wasi)) {
      if (fn === wasi.pathOpenSync) {
        put('wasi_snapshot_preview1', name,
          new WebAssembly.Suspending(wasi.pathOpenAsync));
      }
    }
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
    fileShimsFactory: options.fileShimsFactory,
  });
  const fopenAsync = defaultShims.asyncFileVariants?.fopen;
  for (const [moduleName, fns] of Object.entries(defaultShims)) {
    for (const [name, fn] of Object.entries(fns)) {
      // On the JSPI standalone path (options._jspiSuspend) the
      // async transport shims are supplied Suspending-wrapped,
      // exactly as the dylink import assembly wraps them for a
      // threaded process: the guest observes a plain synchronous
      // socket call and receives its resolved return value. Raw,
      // the call would hand the guest a promise object (read as
      // 0) and every transport operation would silently no-op.
      // fopen is supplied as its asynchronous variant on the
      // same terms: a read open of a file the store does not
      // hold retrieves it through the shared file resolution
      // before the open is decided.
      let value = fn;
      if (options._jspiSuspend && moduleName === 'env') {
        if (XPORT_ASYNC_SHIMS.has(name)) {
          value = new WebAssembly.Suspending(fn);
        } else if (name === 'fopen' && fopenAsync) {
          value = new WebAssembly.Suspending(fopenAsync);
        }
      } else if (moduleName === 'env' && CORO_ASYNC_SHIMS.has(name)) {
        // No JSPI on this path: the coroutine switches get
        // the named-error stub (see CORO_ASYNC_SHIMS above).
        value = coroNoJspiStub(name);
      }
      put(moduleName, name, value);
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
 *  process machinery serves. A module that imports a
 *  file-open name (isFileOpenImport) is refused here by
 *  name, on the same ground: this path runs without a file
 *  space carrying the shared file resolution, and no run
 *  may be served file operations without the retrieval leg
 *  — such a module belongs to the process runtime, which
 *  exportRunnableJs's classification already assigns it.
 *  options: { args, env, stdin,
 *  io, libtcc1 } — io is a text IO partial (default: the
 *  console IO), libtcc1 a libtcc1 unit file's text or bytes.
 *  Returns the exit code. */
function runStandaloneProduct(bytes, options = {}) {
  const io = options.io ? normalizeIO(options.io) : null;
  const module = bytes instanceof WebAssembly.Module
    ? bytes : new WebAssembly.Module(bytes);
  for (const imp of WebAssembly.Module.imports(module)) {
    if (isFileOpenImport(imp.module, imp.name)) {
      throw new TinycError(
        `tinyc: runStandaloneProduct: the module imports ` +
        `${imp.module}.${imp.name}, whose file operations the ` +
        `standalone run path cannot serve: a file open resolves ` +
        `through the shared file resolution (the local store, ` +
        `the memory cache, retrieval from the product's ` +
        `directory), which only the process runtime carries — ` +
        `run the module through a process, or export it with ` +
        `exportRunnableJs, which classifies a file-opening ` +
        `product into the process form`);
    }
  }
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
/** The stdio file backing for a run made through an instance:
 *  guest fopen reads and writes land in the instance's virtual FS
 *  — the same files the host stages with addFile and reads back
 *  with exportFile. A run with no instance behind it gets the shim
 *  layer's private in-memory file space instead (createDefaultShims
 *  with no fileSystem). */
/** One store object per instance, memoized: the object is a
 *  stateless view of the instance's virtual FS, and a stable
 *  identity is what lets every resolution wrapper over the
 *  instance's file space share one resolution state (see
 *  withFileResolution) — a process, a callMain and a product
 *  run over one instance read and cache as one file space. */
const instanceFileSystems = new WeakMap();
function instanceFileSystem(tinyc) {
  let fs = instanceFileSystems.get(tinyc);
  if (fs) return fs;
  fs = {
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
  instanceFileSystems.set(tinyc, fs);
  return fs;
}

/** The product sysroot view over a file space (the store
 *  contract instanceFileSystem and createMemoryFileSystem
 *  implement): the /sysroot scope of a product run's world
 *  carries only the product's own runtime units.
 *
 *  The compiler's sysroot extraction stages a whole build
 *  environment into the instance's virtual FS — headers, the
 *  default libraries' static archives, crt objects, the
 *  content stamp. None of it is the product's: its presence
 *  is explained by the compiler's needs, never by the
 *  program's own function. A product process attached to
 *  that instance therefore reads its file space through
 *  this view:
 *
 *  - a read under /sysroot/ (synchronous or the base's
 *    asynchronous resolution) is served from the base space
 *    only when the path names a unit of the run's own set —
 *    the units its loader has loaded for it, which
 *    `visibleUnitPaths` reports live (a unit the loader
 *    materializes mid-run joins the view as it loads);
 *  - a write under /sysroot/ lands in a run-private overlay
 *    and reads back within the run; it never lands in the
 *    shared sysroot, so one product cannot plant files in
 *    the compiler environment later runs resolve from;
 *  - a remove under /sysroot/ drops only the overlay entry;
 *  - a listing keeps only visible or overlaid entries.
 *
 *  Paths outside /sysroot/ pass through untouched: the rest
 *  of the instance's files are the host's staging surface,
 *  shared with the guest by the instance contract. The
 *  loader's own resolution does not pass through this view
 *  — it reads the instance FS directly, and what it loads
 *  defines the visible set. */
function withProductSysrootView(base, visibleUnitPaths) {
  const overlay = new Map();
  const inSysroot = (p) => p === '/sysroot' || p.startsWith('/sysroot/');
  return {
    read: (p) => {
      if (overlay.has(p)) return overlay.get(p);
      if (inSysroot(p) && !visibleUnitPaths().has(p)) return null;
      return base.read(p);
    },
    // The asynchronous read carries the same gate: a sysroot
    // path outside the visible set is a miss here, so the
    // base space's retrieval leg never reaches for it either.
    // A visible path delegates to the base's full resolution
    // (local → memory → network → write-back into the base).
    readAsync: async (p) => {
      if (overlay.has(p)) return overlay.get(p);
      if (inSysroot(p) && !visibleUnitPaths().has(p)) return null;
      if (typeof base.readAsync === 'function') return base.readAsync(p);
      return base.read(p);
    },
    write: (p, bytes) => {
      if (inSysroot(p)) {
        overlay.set(p, bytes.slice());
        return;
      }
      base.write(p, bytes);
    },
    remove: (p) => {
      if (inSysroot(p)) {
        overlay.delete(p);
        return;
      }
      base.remove(p);
    },
    list: (p) => {
      const baseList = base.list(p);
      const out = new Set();
      if (baseList) {
        const visible = visibleUnitPaths();
        for (const f of baseList) {
          if (!inSysroot(f) || overlay.has(f) || visible.has(f)) {
            out.add(f);
          }
        }
      }
      const prefix = p === '/' ? '/' : p + '/';
      for (const f of overlay.keys()) {
        if (f.startsWith(prefix)) out.add(f);
      }
      return baseList == null && out.size === 0 ? baseList : [...out];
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
// Shared file resolution: local store → memory cache → network.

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
    // The module's identity: two independent attributes the
    // link recorded (see wasm-link.c) — exe (the module may
    // be entered as a program) and dll (it may be loaded as
    // a library). Either may hold without the other;
    // -rdynamic records both. A unit file written before
    // the attributes were recorded separately carries a
    // single "dual" bit instead, which reads as both
    // attributes when set; a unit with neither spelling
    // carries the one attribute its flavor names.
    exe: ('exe' in manifest || 'dll' in manifest || 'dual' in manifest)
      ? (manifest.exe || manifest.dual ? 1 : 0)
      : (manifest.flavor === 2 ? 0 : 1),
    dll: ('exe' in manifest || 'dll' in manifest || 'dual' in manifest)
      ? (manifest.dll || manifest.dual ? 1 : 0)
      : (manifest.flavor === 1 ? 0 : 1),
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
    // A clang side module is a library: it carries the dll
    // attribute and not the exe attribute — this loader loads
    // it as a library only, never enters it as a program.
    exe: 0,
    dll: 1,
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
  'tinyc_coro_swap', 'tinyc_coro_switch',
]);

/** The coroutine switch shims (runtime-shims.mjs): the pair
 *  whose calls suspend the running chain until another chain
 *  switches back.  They are supplied Suspending-wrapped
 *  exactly where the transport pair is (the assemblies
 *  below); on a path that cannot suspend — no JSPI in the
 *  engine, or an entry that is not JSPI-wrapped — they are
 *  supplied as this named-error stub instead, so the first
 *  coroutine switch a guest attempts fails by name rather
 *  than handing the guest a promise it reads as a value. */
const CORO_ASYNC_SHIMS = new Set([
  'tinyc_coro_swap', 'tinyc_coro_switch',
]);

function coroNoJspiStub(name) {
  return () => {
    throw new TinycError(
      `tinyc: ucontext: coroutine switching (${name}) requires ` +
      'WebAssembly.promising (JSPI), which this engine or ' +
      'execution path does not provide');
  };
}

/** The file-open imports: the env layer's fopen and the
 *  WASI layer's path_open. Their asynchronous variants
 *  resolve a read miss through the shared file resolution
 *  (withFileResolution) before the open is decided, so only
 *  a path that can suspend for the resolution — the process
 *  machinery, or a JSPI-driven standalone run — can drive
 *  them; on a synchronous standalone run the env call would
 *  reach only a private in-memory space and the WASI call
 *  nothing at all. Every selection or classification that
 *  turns on the file-open surface tests an import through
 *  this one predicate. */
export function isFileOpenImport(module, name) {
  return (module === 'env' && name === 'fopen') ||
    (module === 'wasi_snapshot_preview1' && name === 'path_open');
}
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
    // The space is wrapped in the shared file resolution
    // when the caller supplies it (options.fileSystemResolver):
    // a read the store does not hold is retrieved from the
    // process's base directory — the base URL is the file
    // space's root — and cached back into the store, on the
    // execution paths that can suspend for it. A caller that
    // supplies no resolver — a composed product whose
    // reachable surface holds no file reference — gets the
    // store itself: the same one space, without the
    // retrieval machinery around it.
    const rawStore = this._fileSystem ?? createMemoryFileSystem();
    const resolvedStore = typeof options.fileSystemResolver === 'function'
      ? options.fileSystemResolver(rawStore,
          { baseHref: this._baseUrl ?? undefined })
      : rawStore;
    // The composed space is read through the product sysroot
    // view, outermost: under /sysroot/ the guest sees only
    // this process's own runtime units (the ones its loader
    // has loaded, which _loadedUnitPaths reports), never the
    // compiler environment the attached instance's extraction
    // staged around them — see withProductSysrootView. The
    // view gates before the resolution sees a path, so a
    // sysroot path outside the visible set is a plain miss:
    // it is never retrieved over the network leg either.
    this._processFileSystem = withProductSysrootView(
      resolvedStore, () => this._loadedUnitPaths());
    // The guest file machinery (the stdio file layer and the
    // WASI fd layer) is likewise the caller's to supply, as
    // factories: a process whose modules can reach no file
    // interface is composed without them.
    this._fileLayerFactory = options.fileLayerFactory ?? null;
    this._fileShimsFactory = options.fileShimsFactory ?? null;
    // The process's WASI shim set: its fd layer works on the
    // same file space, so a file a guest writes through the
    // env shims is the file a WASI module opens, and vice versa.
    this._wasi = createWasiShim(
      { args: this._args, env: options.env ?? {}, stdin: options.stdin,
        fileSystem: this._processFileSystem,
        fileLayerFactory: this._fileLayerFactory },
      this._holder, this._byteIO);
    this._fsWrites = new Map();
    this._nextFsWrite = 1;
    const def = createDefaultShims({
      io: this._byteIO, holder: this._holder, stdin: options.stdin,
      env: options.env ?? {},
      heapBase: 1024, memoryAllocator: true,
      processTable: this.table,
      fileSystem: this._processFileSystem,
      fileShimsFactory: this._fileShimsFactory,
      errnoState: this._errnoState,
      hErrnoState: this._hErrnoState,
    });
    this._defaultEnv = def.env;
    this._asyncFileVariants = def.asyncFileVariants ?? null;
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

  /** The canonical paths of the units this process's loader
   *  has materialized — resolved libraries and loaded module
   *  records. This is the product's own runtime-unit set: the
   *  only /sysroot paths its file space exposes (see
   *  withProductSysrootView). Read live at each file
   *  operation, so a unit joins the set the moment it loads. */
  _loadedUnitPaths() {
    const paths = new Set();
    if (this._libraries) {
      for (const p of this._libraries.keys()) paths.add(p);
    }
    if (this._modules) {
      for (const p of this._modules.keys()) paths.add(p);
    }
    return paths;
  }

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
    // In a threaded simulated-tier process, path_open is
    // supplied as its asynchronous variant (see
    // createWasiShim), wrapped like the blocking shims: a
    // read open of a file the store does not hold retrieves
    // it through the shared file resolution before the open
    // is decided. In the real tier the workers' own WASI
    // sets reach the file space through the coordinator's
    // op-9 read, which resolves the same way.
    if (this._scheduler && this._jspi && this._wasi.pathOpenAsync) {
      put('wasi_snapshot_preview1', 'path_open',
        new WebAssembly.Suspending(this._wasi.pathOpenAsync));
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
      // state stays the coordinator's. fopen is supplied as
      // its asynchronous variant on the same terms: a read
      // open of a file the store does not hold retrieves it
      // through the shared file resolution before the open
      // is decided (in the real tier, through the op-9 read
      // the workers' fopen issues against this file space).
      const fopenAsync = name === 'fopen'
        ? this._asyncFileVariants?.fopen : undefined;
      let value = fn;
      if (this._scheduler && this._jspi &&
          (XPORT_ASYNC_SHIMS.has(name) || fopenAsync)) {
        value = new WebAssembly.Suspending(fopenAsync ?? fn);
      } else if (CORO_ASYNC_SHIMS.has(name)) {
        // This process's path cannot suspend (no JSPI, or an
        // unthreaded process): the coroutine switches get the
        // named-error stub (see CORO_ASYNC_SHIMS above).
        value = coroNoJspiStub(name);
      }
      put('env', name, value);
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
    // The identity gate: a module's identity — its exe and
    // dll attributes — was decided at link time (the flavor,
    // and the second attribute -rdynamic added) and is
    // checked here, at the one load point every role passes
    // through. A module without the exe attribute cannot be
    // entered as a program; a module without the dll
    // attribute cannot be loaded as a library. A module
    // carrying both attributes passes in both roles; loading
    // one as a library runs its initializers only — its main
    // is entered only by the run paths, never by a load.
    if (opts.isMain && !meta.exe) {
      throw new TinycDylinkError(
        `tinyc: cannot run "${canonical}" as a program: the module ` +
        `is a pure library (linked -shared without -rdynamic), so ` +
        `its recorded identity does not allow being entered as an ` +
        `executable — load it as a library, or link it -rdynamic ` +
        `so it carries both attributes`);
    }
    if (!opts.isMain && !meta.dll) {
      throw new TinycDylinkError(
        `tinyc: cannot load "${canonical}" as a library: the module ` +
        `is a pure executable (linked without -rdynamic), so its ` +
        `recorded identity does not allow being loaded as a ` +
        `library — run it as a program, or link it -rdynamic so ` +
        `it carries both attributes`);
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
        result = await this._serveFsRequest(desc, u8());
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
   *  write-through granularity. A read runs the shared file
   *  resolution (the store's readAsync): a file no thread has
   *  staged can still arrive from the process's base
   *  directory, so the worker side needs no retrieval logic
   *  of its own — its synchronous proxy read is answered with
   *  the resolved bytes. */
  async _serveFsRequest(desc, u8) {
    const store = this._processFileSystem;
    switch (desc.fs) {
      case 'read': {
        const bytes = typeof store.readAsync === 'function'
          ? await store.readAsync(desc.path) : store.read(desc.path);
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
      fileLayerFactory: this._fileLayerFactory,
      fileShimsFactory: this._fileShimsFactory,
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
export {
  SCRIPT_DIR_HREF,
  MODULE_URL,
  PAGE_DIR_HREF,
  dirHref,
  assetUrl,
  lineBuffered,
  defaultStdin,
  textEncoder,
  textDecoder,
  WASI_ERRNO,
  WASI_RIGHTS_FD_READ,
  WASI_RIGHTS_FD_WRITE,
  WASI_RIGHTS,
  WASI_FILE_RIGHTS,
  WASI_DIR_RIGHTS,
  WASI_DIR_RIGHTS_INHERITING,
  WASI_FILETYPE,
  createDefaultByteIO,
  createWasiShim,
  globalShimRegistry,
  splitShimKey,
  canonicalShimKey,
  setShimEntry,
  shimEntriesOf,
  createShimContext,
  buildWasmImports,
  assertAllImportsSatisfied,
  runWasmInstance,
  jspiAvailable,
  runWasmModule,
  runWasmModuleSync,
  libtcc1ExportsFromUnit,
  runStandaloneProduct,
  textIOToByteIO,
  instanceFileSystem,
  withProductSysrootView,
  createMemoryFileSystem,
  RTLD_KNOWN,
  SHA256_K,
  sha256Hex,
  base64ToBytes,
  DYLINK_REGISTRY,
  scanJsonObjectEnd,
  parseManifestEnvelopes,
  selectManifest,
  manifestEnvelopeText,
  evaluateJsModule,
  manifestToLibrary,
  libraryFromBytes,
  libraryFromAnyBytes,
  isDylinkUnit,
  DYLINK0_SUB,
  parseDylink0,
  clangLibraryFromBytes,
  isWasmBytes,
  createTransport,
  canonicalModulePath,
  DEFAULT_SEARCH_DIRS,
  SIMD_VARIANT_FILES,
  SIMD_PROBE_BYTES,
  simdProbeCache,
  wasmSimdSupported,
  simdVariantFile,
  searchDirsResolved,
  libraryCandidates,
  vfsDirname,
  VALTYPE_NAMES,
  parseImportTypes,
  VALTYPE_BYTES,
  DEFAULT_CALL_TYPE,
  ulebBytes,
  patchSharedMemoryImport,
  makeWrapperFunction,
  NULL_STUB_FN,
  probeRealTier,
  CB_LOAD_SEQ,
  TR_STATE,
  DIR_BLOCK_TIDS,
  PX_STATE,
  PX_ERR_MAX,
  PX_DONE,
  REGION_CLASSES,
  REGION_TABLE_SIZE,
  REGION_ZERO_MAX,
  ALLOC_LOCK_WORD,
  SIM_BLOCKING_SHIMS,
  XPORT_ASYNC_SHIMS,
  createProcess,
};
