// The stdio file layer for the default shim set: fopen and
// family, file metadata and directory iteration, over the
// store contract (the caller's fileSystem, or a private
// in-memory map). This module is a separate file on purpose:
// createDefaultShims (runtime-shims.mjs) composes it only
// when the caller supplies the factory (options
// .fileShimsFactory), and the standalone product path never
// does — so a runnable JS product whose surface reaches for
// no file interface is built from an import graph that never
// touches this file, and its bundle carries no file machinery
// at all (round 134). Callers that run guests against a file
// space (TinycProcess, the instance run paths, the thread
// worker universe) pass createFileShims in and get exactly
// the table the composed set always had.
//
// ctx carries the primitives of the composing shim set:
// memory accessors (u8, dv, readU32, writeU32, readBytes,
// writeBytes, readCString, writeCStringBytes), the allocator
// (malloc, free, rawMalloc), the error-number recording
// (setErrno, ERRNO), and the standard-stream EOF state the
// file functions share with the core stream helpers
// (isStdinEof, setStdinEof). The layer returns its env
// entries, the asynchronous fopen variant, and the stream
// operations the core stream helpers delegate file handles
// to (streamOps).
export function createFileShims(ctx) {
  const textEncoder = new TextEncoder();
  const {
    u8, dv, readU32, writeU32, writeBytes, readCString,
    writeCStringBytes, setErrno, ERRNO, malloc, free, rawMalloc,
  } = ctx;
  // ---------------------------------------------------------------
  // Streams and files. A FILE* in this layer is an opaque handle
  // value, never a pointer into guest memory: 0, 1 and 2 are the
  // standard streams (stdin reads the run's stdin bytes, stdout
  // writes to io.out, stderr to io.err — the values stdio.h
  // exposes as the stdin/stdout/stderr macros), and fopen hands
  // out fresh handle values above them. An open file's bytes are
  // held in JS and written through to the backing store (the
  // options.fileSystem store, or a private in-memory map) on
  // every write, so a reader that opens the file afterwards —
  // in this run or through the store — sees the content without
  // waiting for fclose.
  // ---------------------------------------------------------------
  const backing = ctx.fileSystem ?? null;
  const memFiles = new Map();
  const backingRead = backing
    ? (p) => backing.read(p)
    : (p) => (memFiles.has(p) ? memFiles.get(p) : null);
  const backingWrite = backing
    ? (p, bytes) => backing.write(p, bytes)
    : (p, bytes) => { memFiles.set(p, bytes.slice()); };
  const backingRemove = backing
    ? (p) => (typeof backing.remove === 'function' ? backing.remove(p) : false)
    : (p) => memFiles.delete(p);
  const backingList = backing
    ? (p) => (typeof backing.list === 'function' ? backing.list(p) : null)
    : (p) => {
        const prefix = p === '/' ? '/' : p + '/';
        return [...memFiles.keys()].filter((k) => k.startsWith(prefix));
      };

  function guestPath(ptr) {
    const raw = readCString(ptr);
    const parts = [];
    for (const seg of raw.split('/')) {
      if (seg === '' || seg === '.') continue;
      if (seg === '..') parts.pop();
      else parts.push(seg);
    }
    return '/' + parts.join('/');
  }

  // handle -> { path, data, pos, readable, writable, append,
  //             eof, err, unget[] } for open files. The standard
  // streams are not in this map; handles 0/1/2 are recognized by
  // value in the stream helpers below.
  const openFiles = new Map();
  let nextHandle = 3;

  function flushStream(st) {
    backingWrite(st.path, st.data);
  }


  // The file-handle arms of the core stream helpers
  // (runtime-shims.mjs): the helpers serve the standard
  // streams themselves and delegate every other handle here.
  const streamOps = {
    getByte(handle) {
      const st = openFiles.get(handle);
      if (!st || !st.readable) return -1;
      if (st.unget.length) return st.unget.pop();
      if (st.pos >= st.data.length) {
        st.eof = true;
        return -1;
      }
      return st.data[st.pos++];
    },
    unget(handle, c) {
      const st = openFiles.get(handle);
      if (st) {
        st.unget.push(c & 0xff);
        st.eof = false;
      }
    },
    read(handle, n) {
      const st = openFiles.get(handle);
      if (!st || !st.readable) return new Uint8Array(0);
      const parts = [];
      let got = 0;
      while (got < n && st.unget.length) {
        parts.push(Uint8Array.of(st.unget.pop()));
        got++;
      }
      if (got < n) {
        const take = Math.min(n - got, st.data.length - st.pos);
        if (take > 0) {
          parts.push(st.data.slice(st.pos, st.pos + take));
          st.pos += take;
          got += take;
        }
      }
      if (got < n) st.eof = true;
      const out = new Uint8Array(got);
      let at = 0;
      for (const p of parts) {
        out.set(p, at);
        at += p.length;
      }
      return out;
    },
    write(handle, bytes) {
      const st = openFiles.get(handle);
      if (!st || !st.writable) return 0;
      if (st.append) st.pos = st.data.length;
      const end = st.pos + bytes.length;
      if (end > st.data.length) {
        const grown = new Uint8Array(end);
        grown.set(st.data);
        st.data = grown;
      }
      st.data.set(bytes, st.pos);
      st.pos = end;
      flushStream(st);
      return bytes.length;
    },
    // setvbuf's file arm: record the requested mode on the
    // stream (a no-op behaviorally — writes go through as
    // they happen); answers whether the handle is an open
    // file at all.
    noteBuffer(handle, buf, mode, size) {
      const st = openFiles.get(handle);
      if (!st) return false;
      st.bufMode = mode;
      st.bufPtr = buf;
      st.bufSize = size;
      return true;
    },
  };

  function fopen(pathPtr, modePtr) {
    const path = guestPath(pathPtr);
    const mode = readCString(modePtr);
    const base = mode[0];
    if (base !== 'r' && base !== 'w' && base !== 'a') {
      setErrno(ERRNO.EINVAL);
      return 0;
    }
    const plus = mode.includes('+');
    if (base === 'r') {
      const data = backingRead(path);
      if (data == null) {
        setErrno(ERRNO.ENOENT);
        return 0;
      }
      const handle = nextHandle++;
      openFiles.set(handle, {
        path, data: data.slice(), pos: 0,
        readable: true, writable: plus, append: false,
        eof: false, err: false, unget: [],
      });
      return handle;
    }
    if (base === 'w') {
      if (mode.includes('x') && backingRead(path) != null) {
        setErrno(ERRNO.EEXIST);
        return 0;
      }
      const handle = nextHandle++;
      const st = {
        path, data: new Uint8Array(0), pos: 0,
        readable: plus, writable: true, append: false,
        eof: false, err: false, unget: [],
      };
      openFiles.set(handle, st);
      flushStream(st);
      return handle;
    }
    // 'a'
    const existing = backingRead(path);
    const handle = nextHandle++;
    openFiles.set(handle, {
      path, data: existing ? existing.slice() : new Uint8Array(0),
      pos: existing ? existing.length : 0,
      readable: plus, writable: true, append: true,
      eof: false, err: false, unget: [],
    });
    return handle;
  }

  // The asynchronous twin of fopen, for the suspending (JSPI)
  // execution paths: a read open the backing store does not
  // hold first runs the shared file resolution (local store →
  // memory cache → network retrieval → write-back; see
  // withFileResolution below), then the
  // synchronous fopen above decides the open exactly as it
  // would for a file that was always there. Opens that create
  // or truncate never retrieve: the network leg serves reads
  // only. The import assembly supplies this variant wrapped
  // in WebAssembly.Suspending exactly where it wraps the
  // async transport shims; everywhere else the synchronous
  // fopen stands and a miss is a plain ENOENT.
  async function fopenAsync(pathPtr, modePtr) {
    if (backing && typeof backing.readAsync === 'function' &&
        readCString(modePtr).startsWith('r')) {
      const path = guestPath(pathPtr);
      if (backingRead(path) == null) {
        await backing.readAsync(path);
      }
    }
    return fopen(pathPtr, modePtr);
  }

  function fclose(handle) {
    const st = openFiles.get(handle);
    if (!st) return handle >= 0 && handle <= 2 ? 0 : -1;
    // A tmpfile stream's backing entry is unlinked at close.
    if (st.temp) backingRemove(st.path);
    else flushStream(st);
    openFiles.delete(handle);
    return 0;
  }

  function fflush(handle) {
    // fflush(NULL) is stream value 0 in C — which is also this
    // layer's stdin handle. Flushing every open file covers both
    // readings and is a no-op for the standard streams.
    if (handle === 0) {
      for (const st of openFiles.values()) flushStream(st);
      return 0;
    }
    const st = openFiles.get(handle);
    if (st) flushStream(st);
    return 0;
  }

  function fseek(handle, offset, whence) {
    const st = openFiles.get(handle);
    if (!st) return -1;
    const base = whence === 0 ? 0 : whence === 1 ? st.pos : st.data.length;
    const np = base + offset;
    if (np < 0) {
      st.err = true;
      setErrno(ERRNO.EINVAL);
      return -1;
    }
    st.pos = np;
    st.eof = false;
    st.unget.length = 0;
    return 0;
  }

  function ftell(handle) {
    const st = openFiles.get(handle);
    return st ? st.pos : -1;
  }

  function rewind(handle) {
    const st = openFiles.get(handle);
    if (!st) return;
    st.pos = 0;
    st.eof = false;
    st.err = false;
    st.unget.length = 0;
  }

  function fgetpos(handle, posPtr) {
    const st = openFiles.get(handle);
    if (!st) return -1;
    dv().setBigInt64(posPtr, BigInt(st.pos), true);
    return 0;
  }

  function fsetpos(handle, posPtr) {
    return fseek(handle, Number(dv().getBigInt64(posPtr, true)), 0);
  }

  function feof(handle) {
    if (handle === 0) return ctx.isStdinEof() ? 1 : 0;
    const st = openFiles.get(handle);
    return st && st.eof ? 1 : 0;
  }

  function ferror(handle) {
    const st = openFiles.get(handle);
    return st && st.err ? 1 : 0;
  }

  function clearerr(handle) {
    if (handle === 0) {
      ctx.setStdinEof(false);
      return;
    }
    const st = openFiles.get(handle);
    if (st) {
      st.eof = false;
      st.err = false;
    }
  }

  function freopen(pathPtr, modePtr, handle) {
    if (!pathPtr) return handle;
    const st = openFiles.get(handle);
    if (st) {
      flushStream(st);
      openFiles.delete(handle);
    }
    const fresh = fopen(pathPtr, modePtr);
    if (!fresh) return 0;
    const nst = openFiles.get(fresh);
    openFiles.delete(fresh);
    openFiles.set(handle, nst);
    return handle;
  }

  function removeFile(pathPtr) {
    if (backingRemove(guestPath(pathPtr))) return 0;
    setErrno(ERRNO.ENOENT);
    return -1;
  }

  function renameFile(oldPtr, newPtr) {
    const data = backingRead(guestPath(oldPtr));
    if (data == null) {
      setErrno(ERRNO.ENOENT);
      return -1;
    }
    backingWrite(guestPath(newPtr), data);
    backingRemove(guestPath(oldPtr));
    return 0;
  }

  // ---------------------------------------------------------------
  // File metadata and directory iteration over the same store.
  // The store is flat (files only, paths absolute); a directory
  // is the prefix other paths hang under, which is also the
  // only way one comes to exist here. stat reports a regular
  // file for a stored path and a directory for a live prefix,
  // in the sysroot <sys/stat.h> layout (thirteen 32-bit fields).
  // opendir snapshots the directory's immediate child names;
  // readdir serves them one at a time in the <dirent.h> layout
  // the sysroot carries (d_ino, d_reclen, d_namlen, then a
  // pointer to the name), with the name in memory this shim set
  // owns until the next readdir on the same DIR or closedir.
  // ---------------------------------------------------------------
  const STAT_SIZE = 52;
  const S_IFREG = 0o100000;
  const S_IFDIR = 0o040000;

  function dirChildren(p) {
    const files = backingList(p);
    if (files == null) return null;
    const prefix = p === '/' ? '/' : p + '/';
    const seen = new Set();
    const names = [];
    for (const f of files) {
      if (!f.startsWith(prefix)) continue;
      const seg = f.slice(prefix.length).split('/')[0];
      if (seg && !seen.has(seg)) {
        seen.add(seg);
        names.push(seg);
      }
    }
    names.sort();
    return names;
  }

  function statPath(pathPtr, bufPtr) {
    const p = guestPath(pathPtr);
    const data = backingRead(p);
    writeBytes(bufPtr, new Uint8Array(STAT_SIZE));
    if (data != null) {
      writeU32(bufPtr + 8, S_IFREG | 0o644);
      writeU32(bufPtr + 12, 1);
      writeU32(bufPtr + 28, data.length);
      return 0;
    }
    if (p === '/' || (dirChildren(p)?.length ?? 0) > 0) {
      writeU32(bufPtr + 8, S_IFDIR | 0o755);
      writeU32(bufPtr + 12, 2);
      return 0;
    }
    setErrno(ERRNO.ENOENT);
    return -1;
  }

  const openDirs = new Map();
  let nextDirId = 1;

  function opendir(pathPtr) {
    const p = guestPath(pathPtr);
    const names = dirChildren(p);
    if (names == null) {
      setErrno(ERRNO.ENOSYS);
      return 0;
    }
    if (p !== '/' && names.length === 0 && backingRead(p) == null) {
      setErrno(ERRNO.ENOENT);
      return 0;
    }
    const id = nextDirId++;
    const dirPtr = malloc(4);
    const direntPtr = malloc(12);
    if (!dirPtr || !direntPtr) {
      free(dirPtr);
      free(direntPtr);
      setErrno(ERRNO.ENOMEM);
      return 0;
    }
    writeU32(dirPtr, id);
    openDirs.set(id, {
      names: ['.', '..', ...names], at: 0, direntPtr, namePtr: 0,
    });
    return dirPtr;
  }

  function readdir(dirPtr) {
    const st = openDirs.get(readU32(dirPtr));
    if (!st) {
      setErrno(ERRNO.EBADF);
      return 0;
    }
    if (st.at >= st.names.length) return 0;
    const name = st.names[st.at++];
    if (st.namePtr) {
      free(st.namePtr);
      st.namePtr = 0;
    }
    const bytes = textEncoder.encode(name);
    st.namePtr = malloc(bytes.length + 1);
    if (!st.namePtr) {
      setErrno(ERRNO.ENOMEM);
      return 0;
    }
    writeCStringBytes(st.namePtr, bytes);
    writeU32(st.direntPtr, 0);
    dv().setUint16(st.direntPtr + 4, 0, true);
    dv().setUint16(st.direntPtr + 6, bytes.length, true);
    writeU32(st.direntPtr + 8, st.namePtr);
    return st.direntPtr;
  }

  function closedir(dirPtr) {
    const id = readU32(dirPtr);
    const st = openDirs.get(id);
    if (!st) {
      setErrno(ERRNO.EBADF);
      return -1;
    }
    openDirs.delete(id);
    if (st.namePtr) free(st.namePtr);
    free(st.direntPtr);
    free(dirPtr);
    return 0;
  }

  // fdopen: in this layer a FILE handle value is the descriptor
  // — the standard streams are 0/1/2 and fopen hands out the
  // values above them — so associating a stream with a
  // descriptor is validating the value and handing it back. The
  // returned stream is the same stream: closing either closes
  // both. The mode's base letter must be a valid one; the
  // descriptor's own direction is what the stream already has.
  function fdopen(fd, modePtr) {
    const base = readCString(modePtr)[0];
    if (base !== 'r' && base !== 'w' && base !== 'a') {
      setErrno(ERRNO.EINVAL);
      return 0;
    }
    if (fd >= 0 && fd <= 2) return fd;
    if (!openFiles.has(fd)) {
      setErrno(ERRNO.EBADF);
      return 0;
    }
    return fd;
  }

  // tmpfile: a binary read/write stream over a backing entry
  // with a generated name no other open can collide with; the
  // entry is unlinked when the stream is closed (see fclose).
  let tmpfileCounter = 0;
  function tmpfile() {
    let path;
    do {
      tmpfileCounter++;
      const rand = Math.floor(Math.random() * 0x100000000).toString(36);
      path = `/tmpfile-${tmpfileCounter.toString(36)}-${rand}`;
    } while (backingRead(path) != null);
    const handle = nextHandle++;
    const st = {
      path, data: new Uint8Array(0), pos: 0,
      readable: true, writable: true, append: false,
      eof: false, err: false, unget: [], temp: true,
    };
    openFiles.set(handle, st);
    flushStream(st);
    return handle;
  }

  // tmpnam: generate a filename that is not the name of an
  // existing file, in the same generated-name space tmpfile's
  // backing entries use (a per-set counter plus a random
  // suffix, checked against the file space), so the two never
  // collide. With a null argument the name is written into an
  // internal buffer owned by this shim set and its address is
  // returned (later calls overwrite it, as the standard
  // allows); otherwise the name goes into the caller's buffer,
  // which the standard sizes at L_tmpnam bytes.
  let tmpnamCounter = 0;
  let tmpnamBuffer = 0;
  function tmpnam(s) {
    let path;
    do {
      tmpnamCounter++;
      const rand = Math.floor(Math.random() * 0x100000000).toString(36);
      path = `/tmpnam-${tmpnamCounter.toString(36)}-${rand}`;
    } while (backingRead(path) != null);
    if (!s && !tmpnamBuffer) tmpnamBuffer = rawMalloc(64);
    const target = s || tmpnamBuffer;
    writeCStringBytes(target, textEncoder.encode(path));
    return target;
  }

  return {
    env: {
      fopen, fclose, fflush, fseek, ftell, rewind, fgetpos,
      fsetpos, feof, ferror, clearerr, freopen,
      remove: removeFile, rename: renameFile,
      stat: statPath, lstat: statPath,
      opendir, readdir, closedir, fdopen, tmpfile, tmpnam,
    },
    fopenAsync,
    streamOps,
  };
}

//
// The one resolution rule for file reads, wherever a read
// happens — the guest stdio paths are its first consumer, and
// the remaining surfaces adopt this same entry rather than
// growing their own. A read looks in the local store first;
// on a miss it retrieves the file from the base directory —
// the current page's directory by default, a product's or
// run's baseUrl where one is in play — under the rule that
// the base directory is the file space's root: the absolute
// path /x/y is the URL <base>/x/y. Retrieved bytes serve the
// read at once and are written back into the store as the
// local cache, so later reads are local; when the write-back
// fails the bytes are kept in the resolution's memory cache
// instead — one cache per store, shared by every wrapper
// over it — and later reads consult the memory cache before
// the network. A successful write-back leaves nothing in
// memory. Writes and removals pass through to the store and
// drop any memory entry for the path, so a file the guest
// itself wrote or removed is never shadowed by a retrieved
// copy. Directory listing never retrieves.
//
// The retrieval channel follows the base URL's protocol —
// the transport selection rule, applied per base: http(s)
// goes through fetch (a non-OK status or a network failure
// is a miss, never content); a file: base can only carry
// script-form content, so the file at that URL is loaded as
// a script and must register its bytes in the file registry
// under its file-space path, as a base64 string or a
// Uint8Array. A file: URL with no registration is a miss.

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

const FILE_REGISTRY = '__TINYC_FILE_REGISTRY__';

function defaultFileBaseHref() {
  if (PAGE_DIR_HREF) return PAGE_DIR_HREF;
  if (SCRIPT_DIR_HREF) return SCRIPT_DIR_HREF;
  try {
    return new URL('./', MODULE_URL).href;
  } catch {
    return null;
  }
}

function fileRegistryBytes(path) {
  const reg = globalThis[FILE_REGISTRY];
  if (!reg || typeof reg !== 'object') return null;
  const value = reg[path];
  if (value == null) return null;
  if (value instanceof Uint8Array) return value;
  if (typeof value === 'string') {
    // Base64: the form a generated payload script carries.
    try {
      const bin = atob(value);
      const out = new Uint8Array(bin.length);
      for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
      return out;
    } catch {
      return null;
    }
  }
  if (Array.isArray(value)) return Uint8Array.from(value);
  return null;
}

/** Retrieve one file's bytes from `url` (the resolution of
 *  the file-space path `vfsPath` against the base), by the
 *  channel the URL's protocol selects. Bytes, or null when
 *  the file is not there to be had. */
async function retrieveFileBytes(url, vfsPath) {
  let protocol = null;
  try {
    protocol = new URL(url).protocol;
  } catch {
    return null;
  }
  if (protocol === 'file:') {
    const seeded = fileRegistryBytes(vfsPath);
    if (seeded) return seeded;
    if (typeof document === 'undefined' || !document.head) return null;
    await new Promise((resolve) => {
      const el = document.createElement('script');
      el.src = url;
      el.async = true;
      el.onload = () => { el.remove(); resolve(); };
      el.onerror = () => { el.remove(); resolve(); };
      document.head.appendChild(el);
    });
    return fileRegistryBytes(vfsPath);
  }
  try {
    const res = await fetch(url);
    if (!res.ok) return null;
    return new Uint8Array(await res.arrayBuffer());
  } catch {
    return null;
  }
}

/** The resolution state of one store — the memory cache and
 *  the in-flight retrievals — shared by every
 *  withFileResolution wrapper over that store: the wrappers
 *  are views of the one resolution, so what an asynchronous
 *  read lands (in the store, or in this cache when the
 *  write-back failed) is what a synchronous read through any
 *  wrapper over the same store sees, and one path is never
 *  retrieved twice at once. */
const fileResolutionStates = new WeakMap();
function fileResolutionState(store) {
  let state = fileResolutionStates.get(store);
  if (!state) {
    state = { memory: new Map(), inflight: new Map() };
    fileResolutionStates.set(store, state);
  }
  return state;
}

/** Wrap a stdio backing store ({ read, write, remove, list })
 *  in the shared file resolution above. The wrapper honours
 *  the same synchronous contract — read stays synchronous
 *  and consults the local store, then the memory cache — and
 *  adds readAsync(path), the full resolution, which the
 *  suspending execution paths drive on a read miss. Options:
 *  { baseHref } — the directory the file space's root maps
 *  to. The base always resolves: an explicit value wins, and
 *  an omitted or null one selects the default chain
 *  (defaultFileBaseHref). No option turns the network leg
 *  off — a file space under this resolution always has it;
 *  the leg is absent only where no base exists at all (the
 *  default chain itself comes up empty). */
export function withFileResolution(store, options = {}) {
  let baseHref = options.baseHref || defaultFileBaseHref();
  if (baseHref && !baseHref.endsWith('/')) baseHref += '/';
  const { memory, inflight } = fileResolutionState(store);
  const read = (path) => {
    const local = store.read(path);
    if (local !== null && local !== undefined) return local;
    return memory.has(path) ? memory.get(path) : null;
  };
  const readAsync = (path) => {
    const local = store.read(path);
    if (local !== null && local !== undefined) {
      return Promise.resolve(local);
    }
    if (memory.has(path)) {
      // A memory hit retries the write-back (the semantics
      // the library surface and the compiler-side resolution
      // share): a write that lands this time evicts the
      // memory entry; one that fails again leaves it.
      const bytes = memory.get(path);
      try {
        const written = store.write(path, bytes);
        if (written && typeof written.then === 'function') {
          written.then(() => { memory.delete(path); }, () => {});
        } else {
          memory.delete(path);
        }
      } catch { /* the entry stays in memory */ }
      return Promise.resolve(bytes);
    }
    if (!baseHref) return Promise.resolve(null);
    let pending = inflight.get(path);
    if (!pending) {
      pending = (async () => {
        try {
          const url = new URL(
            String(path).replace(/^\/+/, ''), baseHref).href;
          const bytes = await retrieveFileBytes(url, path);
          if (bytes === null) return null;
          try {
            const written = store.write(path, bytes);
            if (written && typeof written.then === 'function') {
              written.then(undefined, () => { memory.set(path, bytes); });
            }
          } catch {
            memory.set(path, bytes);
          }
          return bytes;
        } catch {
          return null;
        } finally {
          inflight.delete(path);
        }
      })();
      inflight.set(path, pending);
    }
    return pending;
  };
  return {
    read,
    readAsync,
    write(path, data) {
      const result = store.write(path, data);
      memory.delete(path);
      return result;
    },
    remove(path) {
      const result = typeof store.remove === 'function'
        ? store.remove(path) : false;
      memory.delete(path);
      return result;
    },
    list(prefix) {
      return typeof store.list === 'function' ? store.list(prefix) : null;
    },
  };
}
