// The WASI fd file layer: the preview1 path_* entries and
// the file arms of the fd entries, over the process's one
// file space (the store contract). A separate module on
// purpose: createWasiShim (runtime-core.mjs) composes it
// only when the caller supplies the factory (options
// .fileLayerFactory), and the standalone product path never
// does — so a runnable JS product whose surface reaches for
// no file interface is built from an import graph that never
// touches this file, and its bundle carries no WASI file
// machinery at all (round 134).
//
// ctx carries the shim's shared state: the store, the
// memory holder, the fd table the two layers share (fds,
// with claimFd allocating the next free descriptor into
// it), the iovec and fdstat writers of the core shim, and
// the preview1 constant tables (consts). The layer registers
// the store root as the preopen (fd 3) on creation, and
// returns its entries, the asynchronous path_open variant,
// and the hooks the core fd entries dispatch file handles
// to (hooks).
export function createWasiFileLayer(ctx) {
  const textEncoder = new TextEncoder();
  const textDecoder = new TextDecoder();
  const { store, holder, fds, claimFd } = ctx;
  const iovecs = ctx.iovecs;
  const writeFdstat = ctx.writeFdstat;
  const E = ctx.consts.E;
  const WASI_FILETYPE = ctx.consts.WASI_FILETYPE;
  const WASI_FILE_RIGHTS = ctx.consts.WASI_FILE_RIGHTS;
  const WASI_DIR_RIGHTS = ctx.consts.WASI_DIR_RIGHTS;
  const WASI_DIR_RIGHTS_INHERITING =
    ctx.consts.WASI_DIR_RIGHTS_INHERITING;

  const mem = () => holder.memory;
  const view = () => new DataView(mem().buffer);
  const bytes = () => new Uint8Array(mem().buffer);

  fds.set(3, { kind: 'dir', path: '/' });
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

  const entries = {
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
      let fd;
      if (wantDir || existsDir) {
        fd = claimFd({ kind: 'dir', path: resolved });
      } else {
        const entry = {
          kind: 'file', path: resolved, offset: 0,
          append: (fdflags & 1) !== 0, data: null,
        };
        fd = claimFd(entry);
        if ((oflags & 8) !== 0) { // TRUNC
          entry.data = new Uint8Array(0);
          flushFile(entry);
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
    },  };

  // The asynchronous twin of path_open, for the suspending
  // (JSPI) execution paths: an open without O_CREAT of a path
  // the store does not hold first runs the shared file
  // resolution (local store → memory cache → network
  // retrieval → write-back; see withFileResolution), then the
  // synchronous path_open above decides the open exactly as
  // it would for a file that was always there. An open that
  // creates never retrieves: the network leg serves reads
  // only. The import assembly supplies this variant wrapped
  // in WebAssembly.Suspending exactly where it wraps the
  // async transport shims; everywhere else the synchronous
  // path_open stands and a miss is a plain NOENT. Carried on
  // a non-enumerable property, like the default shims'
  // asyncFileVariants: it is not an import itself.
  async function pathOpenAsync(dirfd, dirflags, pathPtr, pathLen, oflags,
      fsRightsBase, fsRightsInheriting, fdFlags, resultPtr) {
    if (store && typeof store.readAsync === 'function' &&
        (Number(oflags) & 1) === 0) {  // oflags bit 0: CREAT
      const dir = fds.get(dirfd);
      if (dir && dir.kind === 'dir' && mem()) {
        const resolved = resolvePath(
          dir.path, readGuestString(pathPtr, pathLen));
        if (resolved !== null && resolved !== '/' &&
            !isFilePath(resolved) && !isDirPath(resolved)) {
          await store.readAsync(resolved);
        }
      }
    }
    return entries.path_open(dirfd, dirflags, pathPtr, pathLen, oflags,
      fsRightsBase, fsRightsInheriting, fdFlags, resultPtr);
  }

  const hooks = {
    readInto: readFileInto,
    writeFrom: writeFileFrom,
    flush: flushFile,
    dataLength: (e) => fileData(e).length,
    // The dir/file arms of the core fd_fdstat_get.
    fdstat(e, ptr) {
      if (e.kind === 'dir') {
        writeFdstat(ptr, WASI_FILETYPE.DIRECTORY, 0,
          WASI_DIR_RIGHTS, WASI_DIR_RIGHTS_INHERITING);
        return true;
      }
      if (e.kind === 'file') {
        writeFdstat(ptr, WASI_FILETYPE.REGULAR_FILE,
          e.append ? 1 : 0, WASI_FILE_RIGHTS, 0n);
        return true;
      }
      return false;
    },
  };

  return { entries, pathOpenAsync, pathOpen: entries.path_open, hooks };
}
