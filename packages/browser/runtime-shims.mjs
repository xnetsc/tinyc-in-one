// runtime-shims.mjs: default "env" imports for running wasm32
// products compiled from C in the browser.
//
// A C program compiled to wasm32 imports the libc functions it uses.
// There is no libc .a to link in this package, so runWasmModule
// supplies this JS implementation of a common libc subset by
// default (module name "env"). Every function operates on the
// running instance's linear memory.
//
// Timing: the import functions are created before the instance
// exists. They never capture the memory directly — they read it
// through `holder` on every call. The glue (index.mjs) fills
// holder.memory and holder.instance right after instantiation,
// before any entry point (_start) is invoked, so by the time a shim
// can be called the memory is there.
//
// Priority: these are the lowest-priority layer. Per-run shims,
// instance-registered shims, package-global shims and raw
// options.imports entries all override individual entries (see
// index.mjs, buildWasmImports).

const textEncoder = new TextEncoder();
const textDecoder = new TextDecoder();

/** Thrown by the libc exit/abort shims. The runner in index.mjs
 *  catches it and reports { exitCode }, exactly like WASI
 *  proc_exit — exiting a guest program never terminates the host. */
export class ShimExit extends Error {
  constructor(code) {
    super(`tinyc: libc exit(${code})`);
    this.name = 'ShimExit';
    this.exitCode = code;
  }
}

const ALLOC_USED = 0xa110ce11;

/**
 * Build the default shim imports.
 *
 * options:
 *   io        byte IO: { out(Uint8Array), err(Uint8Array),
 *             in() -> Uint8Array|string|null } — stdio output goes
 *             to out/err as bytes; stdin is pulled from `stdin`
 *             first, then from io.in() chunks.
 *   holder    { memory, instance } — filled by the glue after
 *             instantiation (see the timing note above).
 *   stdin     Uint8Array|string served to fread/fgetc before io.in.
 *   heapBase  start address of the shim allocator's heap region in
 *             linear memory (default 65536). The allocator grows
 *             the memory when it runs out.
 *   allocatorState  shared { heapTop, freeHead } for the internal
 *             allocator, so several shim sets (or a process loader)
 *             bump-allocate from one frontier. Default: private.
 *   memoryAllocator  process mode: the allocator state lives in
 *             the memory's reserved header words ([512,516) and
 *             [516,520)) under the spin lock at [520,524), and the
 *             returned allocatorState is the accessor view over
 *             those words. Takes precedence over allocatorState.
 *   errnoState  shared { value, cell } error-number state, so
 *             several shim sets serving one process record
 *             failures into the one errno cell the guest reads
 *             (see the error-number state block). Default:
 *             private to this set.
 *   hErrnoState  the same for the resolver error number
 *             (h_errno, see the resolver state block beside
 *             it). Default: private to this set.
 *   processTable  a WebAssembly.Table that atexit handlers are
 *             resolved through on exit (a process's shared table);
 *             default: the running instance's exported table.
 *   fileSystem  backing store for the stdio file functions
 *             (fopen & family): { read(path) -> Uint8Array|null,
 *             write(path, bytes), remove(path),
 *             list(dirPath) -> array of file paths under the
 *             directory, or null when the store cannot
 *             enumerate }, synchronous, paths absolute and
 *             normalized. Default: a private in-memory map
 *             owned by this shim set, so a run's files live
 *             exactly as long as the run.
 *   args/env  args is accepted for symmetry with the WASI shim
 *             options (the libc shims do not consume argv); env
 *             is the process environment getenv reads.
 *
 * Returns { env: { ... } }, ready to merge into an importObject.
 *
 * Allocator rule: malloc/calloc/realloc/free are served by a simple
 * free-list allocator inside the module's linear memory — unless
 * the module exports its own malloc, in which case the shim
 * forwards allocation calls to the module's own allocator and the
 * internal one never touches the heap. (If the module exports no
 * malloc, nothing else can allocate, so there is no conflict; if it
 * does export one, forwarding keeps exactly one allocator in play.)
 */
export function createDefaultShims(options = {}) {
  const { holder } = options;
  const io = options.io ?? {};
  const emitOut = typeof io.out === 'function' ? io.out : () => {};
  const emitErr = typeof io.err === 'function' ? io.err : () => {};
  const heapBase = options.heapBase ?? 65536;

  // -- linear memory access (always through the holder) --
  const memory = () => holder?.memory ?? null;
  const u8 = () => new Uint8Array(memory().buffer);
  const dv = () => new DataView(memory().buffer);
  const readU32 = (ptr) => dv().getUint32(ptr, true);
  const writeU32 = (ptr, v) => dv().setUint32(ptr, v >>> 0, true);
  const readBytes = (ptr, len) => u8().slice(ptr, ptr + len);
  const writeBytes = (ptr, data) => { u8().set(data, ptr); };
  const readCString = (ptr, max = 1 << 20) => {
    if (!ptr) return '';
    const m = u8();
    let end = ptr;
    while (end < m.length && end - ptr < max && m[end] !== 0) end++;
    // Copy before decoding: TextDecoder refuses views over a
    // shared memory (the real thread tier's workers).
    return textDecoder.decode(m.slice(ptr, end));
  };
  const writeCStringBytes = (ptr, bytes) => {
    writeBytes(ptr, bytes);
    u8()[ptr + bytes.length] = 0;
    return bytes.length;
  };

  // ---------------------------------------------------------------
  // Error number state for this shim set (one per run / process):
  // the file and allocation functions below record the failure
  // code here. <errno.h>'s errno is a macro over the layer's
  // __errno_location accessor: a data symbol cannot be supplied
  // across the import boundary (the same reason stdin/stdout/
  // stderr are macros over handle values), so the accessor
  // allocates a cell in the process's own memory on first use
  // and returns its address. From then on the cell is the
  // guest-visible number: setErrno mirrors every recorded code
  // into it, and perror reads it back, so a guest store through
  // errno is honored exactly as on a hosted system. Each shim
  // set has its own cell, so in a threaded process the number
  // is per-thread. Successful calls never clear it.
  // ---------------------------------------------------------------
  const ERRNO = {
    ENOENT: 2, EBADF: 9, ENOMEM: 12, EEXIST: 17, EINVAL: 22,
    ENOTDIR: 20, ENOSYS: 38,
  };
  // The error-number state: the last code recorded and the
  // address of the guest-visible errno cell once the guest has
  // materialized it (0 until then; see __errno_location). A caller
  // that runs several shim sets for one process passes one
  // shared state object in, so a failure recorded by any set —
  // the pthread layer's semaphore functions among them — lands
  // in the same cell the guest reads. Default: private to this
  // set.
  const errnoState = options.errnoState ?? { value: 0, cell: 0 };
  const setErrno = (code) => {
    errnoState.value = code;
    if (errnoState.cell) writeU32(errnoState.cell, code);
  };

  // The resolver error-number state, the h_errno twin of the
  // state above: <netdb.h>'s h_errno is a macro over this
  // layer's __h_errno_location accessor (glibc's form), the
  // transport layer's resolver records its failure code here,
  // and herror reports the same cell. Sharing works the same
  // way: one shared state object per process when the caller
  // passes one in, private to this set by default, so in a
  // threaded process the number is per-thread.
  const H_ERRNO = { NETDB_INTERNAL: -1 };
  const hErrnoState = options.hErrnoState ?? { value: 0, cell: 0 };
  const setHErrno = (code) => {
    hErrnoState.value = code;
    if (hErrnoState.cell) writeU32(hErrnoState.cell, code);
  };

  // ---------------------------------------------------------------
  // Allocator: first-fit free list over [heapBase, memory end).
  // Block layout: [payloadSize u32][nextOrUsed u32][payload...];
  // the payload pointer handed out is header + 8.
  //
  // In a process (options.memoryAllocator) the allocator state
  // does not live in JS: heapTop and freeHead are words of the
  // process's reserved header span — [512,516) and [516,520) —
  // because in the real thread tier several workers allocate from
  // the same state.  Every mutation (rawMalloc, rawFree,
  // reserveStatic) runs under the spin lock at [520,524): taken
  // with a compare-exchange, released with a store and a notify,
  // and never held across a wait.  In the simulated tier the lock
  // is simply never contended.  Standalone runs keep the state in
  // a plain JS object, exactly as before.
  // ---------------------------------------------------------------
  const memoryAllocator = options.memoryAllocator === true;
  const HDR_HEAP_TOP = 512, HDR_FREE_HEAD = 516, HDR_ALLOC_LOCK = 520;
  const allocState = memoryAllocator
    ? {
        get heapTop() { return dv().getInt32(HDR_HEAP_TOP, true); },
        set heapTop(v) { dv().setInt32(HDR_HEAP_TOP, v | 0, true); },
        get freeHead() { return dv().getInt32(HDR_FREE_HEAD, true); },
        set freeHead(v) { dv().setInt32(HDR_FREE_HEAD, v | 0, true); },
      }
    : options.allocatorState ?? { heapTop: 0, freeHead: 0 };

  function allocLock() {
    if (!memoryAllocator) return;
    for (;;) {
      // the view is rebuilt per attempt: growing a non-shared
      // memory replaces its buffer
      const words = new Int32Array(memory().buffer);
      if (Atomics.compareExchange(words, HDR_ALLOC_LOCK / 4, 0, 1) === 0)
        return;
    }
  }
  function allocUnlock() {
    if (!memoryAllocator) return;
    const words = new Int32Array(memory().buffer);
    Atomics.store(words, HDR_ALLOC_LOCK / 4, 0);
    Atomics.notify(words, HDR_ALLOC_LOCK / 4, 1);
  }
  function withAllocLock(fn) {
    if (!memoryAllocator) return fn();
    allocLock();
    try { return fn(); } finally { allocUnlock(); }
  }

  const moduleAllocator = () => {
    const ex = holder?.instance?.exports;
    return ex && typeof ex.malloc === 'function' ? ex : null;
  };

  function ensureCapacity(end) {
    const mem = memory();
    if (!mem) return false;
    if (mem.buffer.byteLength >= end) return true;
    const pages = Math.ceil((end - mem.buffer.byteLength) / 65536);
    try {
      mem.grow(pages);
      return true;
    } catch {
      return false;
    }
  }

  function rawMallocImpl(size) {
    size = Math.max(8, (size + 7) & ~7);
    let prev = 0;
    let cur = allocState.freeHead;
    while (cur) {
      const csize = readU32(cur);
      const cnext = readU32(cur + 4);
      if (csize >= size) {
        if (csize - size >= 16) {
          // split: tail stays on the free list
          const rem = cur + 8 + size;
          writeU32(rem, csize - size - 8);
          writeU32(rem + 4, cnext);
          writeU32(cur, size);
          if (prev) writeU32(prev + 4, rem); else allocState.freeHead = rem;
        } else {
          if (prev) writeU32(prev + 4, cnext); else allocState.freeHead = cnext;
        }
        writeU32(cur + 4, ALLOC_USED);
        return cur + 8;
      }
      prev = cur;
      cur = cnext;
    }
    if (!allocState.heapTop) allocState.heapTop = heapBase;
    const header = allocState.heapTop;
    const end = header + 8 + size;
    if (!ensureCapacity(end)) return 0;
    writeU32(header, size);
    writeU32(header + 4, ALLOC_USED);
    allocState.heapTop = end;
    return header + 8;
  }

  function rawFreeImpl(ptr) {
    if (!ptr) return;
    const header = ptr - 8;
    if (readU32(header + 4) !== ALLOC_USED) return; // foreign/double free
    writeU32(header + 4, allocState.freeHead);
    allocState.freeHead = header;
  }

  // Reserve a static region of `size` bytes at the allocator
  // frontier and return its base address. Used by the process
  // loader to place a module's static span; the region is never
  // freed (module memory is retained for the process's life).
  function reserveStaticImpl(size, align = 16) {
    if (!allocState.heapTop) allocState.heapTop = heapBase;
    const base = (allocState.heapTop + (align - 1)) & ~(align - 1);
    const end = base + size;
    if (!ensureCapacity(end))
      throw new Error(`tinyc: cannot grow linear memory to reserve ${size} bytes at ${base}`);
    allocState.heapTop = end;
    return base;
  }

  function rawMalloc(size) { return withAllocLock(() => rawMallocImpl(size)); }
  function rawFree(ptr) { return withAllocLock(() => rawFreeImpl(ptr)); }
  function reserveStatic(size, align) {
    return withAllocLock(() => reserveStaticImpl(size, align));
  }

  function malloc(size) {
    const own = moduleAllocator();
    const ptr = own ? own.malloc(size) : rawMalloc(size);
    if (!ptr && size) setErrno(ERRNO.ENOMEM);
    return ptr;
  }

  function free(ptr) {
    const own = moduleAllocator();
    if (own && typeof own.free === 'function') {
      own.free(ptr);
      return;
    }
    rawFree(ptr);
  }

  function calloc(n, size) {
    const own = moduleAllocator();
    if (own && typeof own.calloc === 'function') return own.calloc(n, size);
    const total = n * size;
    const ptr = malloc(total);
    if (ptr) writeBytes(ptr, new Uint8Array(total));
    return ptr;
  }

  function realloc(ptr, size) {
    if (!ptr) return malloc(size);
    if (size === 0) {
      free(ptr);
      return 0;
    }
    const own = moduleAllocator();
    if (own) {
      if (typeof own.realloc === 'function') return own.realloc(ptr, size);
      const np = own.malloc(size);
      if (!np) {
        setErrno(ERRNO.ENOMEM);
        return 0;
      }
      // The preserved prefix is what matters; bytes past the old
      // block's end land in the new block's uninitialized tail.
      writeBytes(np, readBytes(ptr, size));
      if (typeof own.free === 'function') own.free(ptr);
      return np;
    }
    const oldSize = readU32(ptr - 8);
    if (size <= oldSize) return ptr;
    const np = rawMalloc(size);
    if (!np) {
      setErrno(ERRNO.ENOMEM);
      return 0;
    }
    writeBytes(np, readBytes(ptr, oldSize));
    rawFree(ptr);
    return np;
  }

  // ---------------------------------------------------------------
  // Memory and string functions
  // ---------------------------------------------------------------
  function memcpy(dest, src, n) {
    writeBytes(dest, readBytes(src, n)); // readBytes copies: overlap-safe
    return dest;
  }
  function memmove(dest, src, n) {
    writeBytes(dest, readBytes(src, n));
    return dest;
  }
  function memset(ptr, value, n) {
    u8().fill(value & 0xff, ptr, ptr + n);
    return ptr;
  }
  function memcmp(a, b, n) {
    const ma = u8();
    for (let i = 0; i < n; i++) {
      const d = ma[a + i] - ma[b + i];
      if (d !== 0) return d;
    }
    return 0;
  }
  function strlen(ptr) {
    const m = u8();
    let n = 0;
    while (m[ptr + n] !== 0) n++;
    return n;
  }
  function strcpy(dest, src) {
    writeBytes(dest, readBytes(src, strlen(src) + 1));
    return dest;
  }
  function strncpy(dest, src, n) {
    const m = u8();
    let i = 0;
    while (i < n && m[src + i] !== 0) {
      m[dest + i] = m[src + i];
      i++;
    }
    while (i < n) m[dest + i++] = 0;
    return dest;
  }
  function strcat(dest, src) {
    writeBytes(dest + strlen(dest), readBytes(src, strlen(src) + 1));
    return dest;
  }
  function strncat(dest, src, n) {
    const m = u8();
    const at = dest + strlen(dest);
    let i = 0;
    while (i < n && m[src + i] !== 0) {
      m[at + i] = m[src + i];
      i++;
    }
    m[at + i] = 0;
    return dest;
  }
  function strcmp(a, b) {
    const m = u8();
    let i = 0;
    for (;;) {
      const d = m[a + i] - m[b + i];
      if (d !== 0 || m[a + i] === 0) return d;
      i++;
    }
  }
  function strncmp(a, b, n) {
    const m = u8();
    for (let i = 0; i < n; i++) {
      const d = m[a + i] - m[b + i];
      if (d !== 0 || m[a + i] === 0) return d;
    }
    return 0;
  }
  function strchr(ptr, c) {
    const m = u8();
    const want = c & 0xff;
    let i = 0;
    for (;;) {
      if (m[ptr + i] === want) return ptr + i;
      if (m[ptr + i] === 0) return 0;
      i++;
    }
  }
  function strrchr(ptr, c) {
    const m = u8();
    const want = c & 0xff;
    let found = 0;
    let i = 0;
    for (;;) {
      if (m[ptr + i] === want) found = ptr + i;
      if (m[ptr + i] === 0) return found;
      i++;
    }
  }
  function strstr(haystack, needle) {
    const h = readCString(haystack);
    const ndl = readCString(needle);
    if (ndl === '') return haystack;
    const idx = h.indexOf(ndl);
    return idx < 0 ? 0 : haystack + textEncoder.encode(h.slice(0, idx)).length;
  }
  function strdup(ptr) {
    const copy = readBytes(ptr, strlen(ptr) + 1);
    const dest = malloc(copy.length);
    if (dest) writeBytes(dest, copy);
    return dest;
  }
  function memchr(ptr, c, n) {
    const m = u8();
    const want = c & 0xff;
    for (let i = 0; i < n; i++) {
      if (m[ptr + i] === want) return ptr + i;
    }
    return 0;
  }
  function strspn(ptr, acceptPtr) {
    const s = readCString(ptr);
    const accept = readCString(acceptPtr);
    let n = 0;
    while (n < s.length && accept.includes(s[n])) n++;
    return n;
  }
  function strcspn(ptr, rejectPtr) {
    const s = readCString(ptr);
    const reject = readCString(rejectPtr);
    let n = 0;
    while (n < s.length && !reject.includes(s[n])) n++;
    return n;
  }
  function strpbrk(ptr, acceptPtr) {
    const n = strcspn(ptr, acceptPtr);
    return n < strlen(ptr) ? ptr + n : 0;
  }
  let strtokSave = 0;
  function strtok(ptr, delimPtr) {
    const delim = readCString(delimPtr);
    let start;
    if (ptr) {
      start = ptr;
    } else {
      if (!strtokSave) return 0;
      start = strtokSave;
    }
    const m = u8();
    let i = start;
    while (m[i] !== 0 && delim.includes(String.fromCharCode(m[i]))) i++;
    if (m[i] === 0) {
      strtokSave = 0;
      return 0;
    }
    const token = i;
    while (m[i] !== 0 && !delim.includes(String.fromCharCode(m[i]))) i++;
    if (m[i] !== 0) {
      m[i] = 0;
      strtokSave = i + 1;
    } else {
      strtokSave = 0;
    }
    return token;
  }
  function strerrorText(errnum) {
    // The C-locale texts for the error codes this layer records
    // (and the common codes a guest can name itself).
    const table = {
      0: 'Success',
      1: 'Operation not permitted',
      2: 'No such file or directory',
      9: 'Bad file descriptor',
      12: 'Cannot allocate memory',
      17: 'File exists',
      22: 'Invalid argument',
      38: 'Function not implemented',
    };
    return table[errnum] ?? `Unknown error ${errnum | 0}`;
  }
  function strerror(errnum) {
    const bytes = textEncoder.encode(strerrorText(errnum));
    const buf = malloc(bytes.length + 1);
    if (buf) writeCStringBytes(buf, bytes);
    return buf;
  }
  function hstrerrorText(errnum) {
    // glibc's resolver error texts, verbatim: the negative
    // codes are the internal error, the four positive codes
    // are the h_errno values <netdb.h> publishes, and any
    // other positive code is unnamed.
    if (errnum < 0) return 'Resolver internal error';
    const table = {
      0: 'Resolver Error 0 (no error)',
      1: 'Unknown host',
      2: 'Host name lookup failure',
      3: 'Unknown server error',
      4: 'No address associated with name',
    };
    return table[errnum] ?? 'Unknown resolver error';
  }
  function hstrerror(errnum) {
    const bytes = textEncoder.encode(hstrerrorText(errnum));
    const buf = malloc(bytes.length + 1);
    if (buf) writeCStringBytes(buf, bytes);
    return buf;
  }
  function strcoll(a, b) {
    return strcmp(a, b);
  }
  function strxfrm(dest, src, n) {
    const len = strlen(src);
    if (dest && n > 0) {
      const take = Math.min(len, n - 1);
      writeBytes(dest, readBytes(src, take));
      u8()[dest + take] = 0;
    }
    return len;
  }

  // ---------------------------------------------------------------
  // ctype: table-driven. Flags per byte: upper/lower/digit/space/
  // punct/cntrl/xdigit/blank.
  // ---------------------------------------------------------------
  const CT = (() => {
    const t = new Uint8Array(256);
    const U = 1, L = 2, D = 4, S = 8, P = 16, C = 32, X = 64, B = 128;
    for (let c = 0x00; c < 0x20; c++) t[c] |= C;
    t[0x7f] |= C;
    for (let c = 0x30; c <= 0x39; c++) t[c] |= D | X;
    for (let c = 0x41; c <= 0x46; c++) t[c] |= X;
    for (let c = 0x61; c <= 0x66; c++) t[c] |= X;
    for (let c = 0x41; c <= 0x5a; c++) t[c] |= U;
    for (let c = 0x61; c <= 0x7a; c++) t[c] |= L;
    for (const c of [0x20, 0x09, 0x0a, 0x0b, 0x0c, 0x0d]) t[c] |= S;
    t[0x20] |= B;
    t[0x09] |= B;
    for (let c = 0x21; c <= 0x7e; c++) {
      if (!(t[c] & (U | L | D))) t[c] |= P;
    }
    return { t, U, L, D, S, P, C, X, B };
  })();
  const ctFlag = (bit) => (c) =>
    c >= 0 && c <= 255 ? (CT.t[c] & bit ? 1 : 0) : 0;
  const isupper = ctFlag(CT.U);
  const islower = ctFlag(CT.L);
  const isdigit = ctFlag(CT.D);
  const isspace = ctFlag(CT.S);
  const ispunct = ctFlag(CT.P);
  const iscntrl = ctFlag(CT.C);
  const isxdigit = ctFlag(CT.X);
  const isblank = ctFlag(CT.B);
  const isalpha = (c) => (isupper(c) || islower(c) ? 1 : 0);
  const isalnum = (c) => (isalpha(c) || isdigit(c) ? 1 : 0);
  const isprint = (c) => (c >= 0x20 && c <= 0x7e ? 1 : 0);
  const isgraph = (c) => (c >= 0x21 && c <= 0x7e ? 1 : 0);
  const tolower = (c) => (isupper(c) ? c + 32 : c);
  const toupper = (c) => (islower(c) ? c - 32 : c);

  // ---------------------------------------------------------------
  // stdlib conversions
  // ---------------------------------------------------------------
  function scanInt(ptr, base) {
    const s = readCString(ptr);
    let i = 0;
    while (i < s.length && ' \t\n\v\f\r'.includes(s[i])) i++;
    let sign = 1n;
    if (s[i] === '+' || s[i] === '-') {
      if (s[i] === '-') sign = -1n;
      i++;
    }
    let b = base;
    if (b === 0) {
      if (s[i] === '0' && (s[i + 1] === 'x' || s[i + 1] === 'X')) b = 16;
      else if (s[i] === '0') b = 8;
      else b = 10;
    }
    if (b === 16 && s[i] === '0' && (s[i + 1] === 'x' || s[i + 1] === 'X')) i += 2;
    const digits = '0123456789abcdefghijklmnopqrstuvwxyz';
    let value = 0n;
    let any = false;
    while (i < s.length) {
      const d = digits.indexOf(s[i].toLowerCase());
      if (d < 0 || d >= b) break;
      value = value * BigInt(b) + BigInt(d);
      i++;
      any = true;
    }
    return { value: sign * value, consumed: any ? i : 0, any };
  }
  function finishEndptr(endptr, ptr, consumed) {
    if (endptr) writeU32(endptr, ptr + consumed);
  }
  const I32_MIN = -2147483648n;
  const I32_MAX = 2147483647n;
  const U32_MAX = 4294967295n;
  function clampBig(v, lo, hi) {
    return v < lo ? lo : v > hi ? hi : v;
  }
  function strtol(ptr, endptr, base) {
    const r = scanInt(ptr, base | 0);
    finishEndptr(endptr, ptr, r.consumed);
    return Number(clampBig(r.value, I32_MIN, I32_MAX));
  }
  function strtoul(ptr, endptr, base) {
    const r = scanInt(ptr, base | 0);
    finishEndptr(endptr, ptr, r.consumed);
    return Number(clampBig(r.value, 0n, U32_MAX)) >>> 0;
  }
  function strtoll(ptr, endptr, base) {
    const r = scanInt(ptr, base | 0);
    finishEndptr(endptr, ptr, r.consumed);
    return r.value;
  }
  function strtoull(ptr, endptr, base) {
    const r = scanInt(ptr, base | 0);
    finishEndptr(endptr, ptr, r.consumed);
    return r.value < 0n ? 0n : r.value;
  }
  function scanFloat(ptr) {
    const s = readCString(ptr);
    const m = /^[\s]*[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?/.exec(s) ??
      /^[\s]*[+-]?(inf(inity)?|nan)/i.exec(s);
    if (!m) return { value: 0, consumed: 0 };
    return { value: parseFloat(m[0]), consumed: m[0].length };
  }
  function strtod(ptr, endptr) {
    const r = scanFloat(ptr);
    finishEndptr(endptr, ptr, r.consumed);
    return r.value;
  }
  function strtof(ptr, endptr) {
    return Math.fround(strtod(ptr, endptr));
  }
  function atoi(ptr) {
    return Number(clampBig(scanInt(ptr, 10).value, I32_MIN, I32_MAX));
  }
  function atol(ptr) {
    return atoi(ptr);
  }
  function atoll(ptr) {
    return scanInt(ptr, 10).value;
  }
  function atof(ptr) {
    return scanFloat(ptr).value;
  }
  const abs = (v) => Math.abs(v | 0);
  const labs = (v) => Math.abs(v | 0);
  const llabs = (v) => (v < 0n ? -v : v);

  // div/ldiv return their { quot, rem } struct as two i32
  // results, so the JS return value is the pair as an array,
  // which is what a multi-value wasm import reads back. The
  // quotient truncates toward zero and the remainder takes the
  // dividend's sign, as in C. (Division by zero and the
  // INT_MIN / -1 overflow are undefined in C.)
  function div(numer, denom) {
    const q = Math.trunc(numer / denom);
    return [q | 0, (numer - q * denom) | 0];
  }
  const ldiv = div;

  // lldiv's struct is 16 bytes, so it travels through the
  // hidden pointer the caller passes as the first argument:
  // write quot and rem as little-endian i64s there and return
  // nothing. BigInt division truncates toward zero, as in C.
  // (Division by zero and the LLONG_MIN / -1 overflow are
  // undefined in C; here they raise instead of trapping.)
  function lldiv(sret, numer, denom) {
    const q = numer / denom;
    const view = dv();
    view.setBigInt64(sret, q, true);
    view.setBigInt64(sret + 8, numer - q * denom, true);
  }

  // qsort/bsearch call the guest comparator through the module's
  // indirect function table — the same route atexit handlers
  // take. Without a table there is nothing to call through, and
  // the functions leave the array as it is.
  function comparatorFn(cmpPtr) {
    const table = options.processTable ??
      holder?.instance?.exports?.__indirect_function_table;
    if (!table || typeof table.get !== 'function') return null;
    const fn = table.get(cmpPtr);
    return typeof fn === 'function' ? fn : null;
  }
  function qsort(base, nmemb, size, cmpPtr) {
    const cmp = comparatorFn(cmpPtr);
    if (!cmp || nmemb < 2 || size <= 0) return;
    // Sort an index permutation, comparing through the elements'
    // real addresses, then apply the permutation in one pass.
    const order = Array.from({ length: nmemb }, (_, i) => i);
    order.sort((ia, ib) => cmp(base + ia * size, base + ib * size) | 0);
    const items = order.map((i) => readBytes(base + i * size, size));
    for (let i = 0; i < nmemb; i++) writeBytes(base + i * size, items[i]);
  }
  function bsearch(key, base, nmemb, size, cmpPtr) {
    const cmp = comparatorFn(cmpPtr);
    if (!cmp) return 0;
    let lo = 0;
    let hi = nmemb - 1;
    while (lo <= hi) {
      const mid = (lo + hi) >> 1;
      const r = cmp(key, base + mid * size) | 0;
      if (r === 0) return base + mid * size;
      if (r < 0) hi = mid - 1;
      else lo = mid + 1;
    }
    return 0;
  }

  let randState = 1;
  function srand(seed) {
    randState = seed >>> 0 || 1;
  }
  function rand() {
    randState = (Math.imul(randState, 1103515245) + 12345) & 0x7fffffff;
    return (randState >> 16) & 0x7fff;
  }

  // ---------------------------------------------------------------
  // exit / atexit (minimal semantics): handlers are C function
  // pointers — wasm table indices. They can only be invoked if the
  // module exports its indirect function table; when it does not,
  // handlers are skipped and exit still unwinds via ShimExit.
  // ---------------------------------------------------------------
  const atexitHandlers = [];
  function atexit(fnPtr) {
    atexitHandlers.push(fnPtr);
    return 0;
  }
  function exit(code) {
    const table = options.processTable ??
      holder?.instance?.exports?.__indirect_function_table;
    if (table && typeof table.get === 'function') {
      for (let i = atexitHandlers.length - 1; i >= 0; i--) {
        try {
          const fn = table.get(atexitHandlers[i]);
          if (typeof fn === 'function') fn();
        } catch {
          // A failing handler must not mask the exit itself.
        }
      }
    }
    throw new ShimExit(code | 0);
  }
  function abort() {
    throw new ShimExit(134);
  }

  // ---------------------------------------------------------------
  // stdin: `options.stdin` bytes first, then io.in() chunks.
  // ---------------------------------------------------------------
  let stdinBuf = null;
  let stdinPos = 0;
  const pushback = [];
  if (options.stdin != null) {
    stdinBuf =
      typeof options.stdin === 'string'
        ? textEncoder.encode(options.stdin)
        : options.stdin;
  }
  function stdinPull() {
    if (stdinBuf && stdinPos < stdinBuf.length) return true;
    if (typeof io.in === 'function') {
      const chunk = io.in();
      if (chunk == null) return false;
      const b = typeof chunk === 'string' ? textEncoder.encode(chunk) : chunk;
      if (!b || b.length === 0) return false;
      stdinBuf = b;
      stdinPos = 0;
      return true;
    }
    return false;
  }
  function stdinRead(n) {
    const parts = [];
    let got = 0;
    while (got < n) {
      if (pushback.length) {
        parts.push(Uint8Array.of(pushback.pop()));
        got++;
        continue;
      }
      if (!stdinPull()) break;
      const take = Math.min(n - got, stdinBuf.length - stdinPos);
      parts.push(stdinBuf.slice(stdinPos, stdinPos + take));
      stdinPos += take;
      got += take;
    }
    const result = new Uint8Array(got);
    let at = 0;
    for (const p of parts) {
      result.set(p, at);
      at += p.length;
    }
    return result;
  }

  // ---------------------------------------------------------------
  // stdio. Variadic functions receive a va_list pointer: TCC's
  // wasm32 va_list is a pointer into a memory region where the
  // variadic arguments are laid out in order, each at its natural
  // alignment — i32/pointers in 4-byte slots, i64 and f64 in
  // 8-byte slots aligned to 8. printf's format parsing happens
  // here in JS, reading the format string from linear memory.
  //
  // FILE* routing: stream values are opaque in this shim. Output
  // goes to io.out, except stream value 2 (stderr's conventional
  // value), which goes to io.err. fread/fgetc read stdin.
  // ---------------------------------------------------------------
  function makeVa(vaPtr) {
    let cur = vaPtr;
    const alignTo = (n) => {
      cur = (cur + n - 1) & ~(n - 1);
    };
    return {
      i32() {
        alignTo(4);
        const v = dv().getInt32(cur, true);
        cur += 4;
        return v;
      },
      u32() {
        alignTo(4);
        const v = dv().getUint32(cur, true);
        cur += 4;
        return v;
      },
      i64() {
        alignTo(8);
        const v = dv().getBigInt64(cur, true);
        cur += 8;
        return v;
      },
      u64() {
        alignTo(8);
        const v = dv().getBigUint64(cur, true);
        cur += 8;
        return v;
      },
      f64() {
        alignTo(8);
        const v = dv().getFloat64(cur, true);
        cur += 8;
        return v;
      },
    };
  }

  function padSpaces(s, width, left) {
    if (s.length >= width) return s;
    const p = ' '.repeat(width - s.length);
    return left ? s + p : p + s;
  }

  function fmtInteger(digits, sign, prefix, flags, width, precision) {
    let body = digits;
    if (precision >= 0) body = body.padStart(precision, '0');
    const head = sign + prefix;
    if (flags.includes('0') && !flags.includes('-') && precision < 0) {
      const total = head.length + body.length;
      if (total < width) body = '0'.repeat(width - total) + body;
      return head + body;
    }
    return padSpaces(head + body, width, flags.includes('-'));
  }

  function fmtFloatNumber(body, flags, width) {
    let sign = '';
    let rest = body;
    if (rest.startsWith('-')) {
      sign = '-';
      rest = rest.slice(1);
    } else if (flags.includes('+')) {
      sign = '+';
    } else if (flags.includes(' ')) {
      sign = ' ';
    }
    const special = /^(inf|nan)/i.test(rest);
    if (flags.includes('0') && !flags.includes('-') && !special) {
      const total = sign.length + rest.length;
      if (total < width) rest = '0'.repeat(width - total) + rest;
      return sign + rest;
    }
    return padSpaces(sign + rest, width, flags.includes('-'));
  }

  function expParts(s) {
    const [mant, exp] = s.split('e');
    const e = parseInt(exp, 10);
    return [mant, (e < 0 ? '-' : '+') + String(Math.abs(e)).padStart(2, '0')];
  }
  function fmtE(v, precision, upper) {
    if (Number.isNaN(v)) return upper ? 'NAN' : 'nan';
    if (!Number.isFinite(v)) return (v > 0 ? '' : '-') + (upper ? 'INF' : 'inf');
    const [mant, e] = expParts(v.toExponential(precision));
    return mant + (upper ? 'E' : 'e') + e;
  }
  function fmtF(v, precision, upper) {
    if (Number.isNaN(v)) return upper ? 'NAN' : 'nan';
    if (!Number.isFinite(v)) return (v > 0 ? '' : '-') + (upper ? 'INF' : 'inf');
    return v.toFixed(precision);
  }
  function fmtG(v, precision, upper, alt) {
    if (Number.isNaN(v) || !Number.isFinite(v)) return fmtF(v, 0, upper);
    const p = precision <= 0 ? 1 : precision;
    let s = v.toPrecision(p);
    if (!alt) {
      const strip = (m) =>
        m.includes('.') ? m.replace(/0+$/, '').replace(/\.$/, '') : m;
      if (s.includes('e')) {
        const [m, e] = s.split('e');
        s = strip(m) + 'e' + e;
      } else {
        s = strip(s);
      }
      s = s.replace(/e([+-])(\d)$/, 'e$10$2');
    }
    return upper ? s.toUpperCase() : s;
  }

  function convert(conv, { flags, width, precision, length, va }, outLen) {
    switch (conv) {
      case 'd':
      case 'i': {
        let sign = '';
        let digits;
        if (length === 'll') {
          const v = va.i64();
          if (v < 0n) {
            sign = '-';
            digits = (-v).toString(10);
          } else digits = v.toString(10);
          if (v === 0n && precision === 0) digits = '';
        } else {
          let v = va.i32();
          if (length === 'hh') v = (v << 24) >> 24;
          else if (length === 'h') v = (v << 16) >> 16;
          if (v < 0) {
            sign = '-';
            digits = String(-v);
          } else digits = String(v);
          if (v === 0 && precision === 0) digits = '';
        }
        if (!sign && flags.includes('+')) sign = '+';
        else if (!sign && flags.includes(' ')) sign = ' ';
        return fmtInteger(digits, sign, '', flags, width, precision);
      }
      case 'u':
      case 'x':
      case 'X':
      case 'o': {
        const radix = conv === 'u' ? 10 : conv === 'o' ? 8 : 16;
        let digits;
        let isZero;
        if (length === 'll') {
          const v = va.u64();
          isZero = v === 0n;
          digits = v.toString(radix);
          if (isZero && precision === 0) digits = '';
        } else {
          let v = va.u32();
          if (length === 'hh') v &= 0xff;
          else if (length === 'h') v &= 0xffff;
          isZero = v === 0;
          digits = v.toString(radix);
          if (isZero && precision === 0) digits = '';
        }
        if (conv === 'X') digits = digits.toUpperCase();
        let prefix = '';
        if (flags.includes('#') && conv !== 'u') {
          if (conv === 'o') {
            if (!digits.startsWith('0')) prefix = '0';
          } else if (!isZero) {
            prefix = conv === 'X' ? '0X' : '0x';
          }
        }
        return fmtInteger(digits, '', prefix, flags, width, precision);
      }
      case 'c': {
        const ch = String.fromCharCode(va.i32() & 0xff);
        return padSpaces(ch, width, flags.includes('-'));
      }
      case 's': {
        const ptr = va.u32();
        let s = ptr ? readCString(ptr) : '(null)';
        if (precision >= 0) s = s.slice(0, precision);
        return padSpaces(s, width, flags.includes('-'));
      }
      case 'p': {
        const ptr = va.u32();
        return padSpaces('0x' + ptr.toString(16), width, flags.includes('-'));
      }
      case 'f':
      case 'F':
        return fmtFloatNumber(
          fmtF(va.f64(), precision < 0 ? 6 : precision, conv === 'F'),
          flags,
          width,
        );
      case 'e':
      case 'E':
        return fmtFloatNumber(
          fmtE(va.f64(), precision < 0 ? 6 : precision, conv === 'E'),
          flags,
          width,
        );
      case 'g':
      case 'G':
        return fmtFloatNumber(
          fmtG(va.f64(), precision < 0 ? 6 : precision, conv === 'G', flags.includes('#')),
          flags,
          width,
        );
      case 'a':
      case 'A': {
        const v = va.f64();
        return fmtFloatNumber(String(v), flags, width);
      }
      case 'n': {
        const ptr = va.u32();
        if (ptr) {
          if (length === 'll') dv().setBigInt64(ptr, BigInt(outLen), true);
          else dv().setInt32(ptr, outLen, true);
        }
        return '';
      }
      default:
        return '%' + conv;
    }
  }

  function formatString(fmtPtr, vaPtr) {
    const fmt = readCString(fmtPtr);
    const va = makeVa(vaPtr);
    let out = '';
    let i = 0;
    while (i < fmt.length) {
      if (fmt[i] !== '%') {
        out += fmt[i++];
        continue;
      }
      i++;
      if (fmt[i] === '%') {
        out += '%';
        i++;
        continue;
      }
      let flags = '';
      while (i < fmt.length && '-+ #0'.includes(fmt[i])) flags += fmt[i++];
      let width = 0;
      if (fmt[i] === '*') {
        width = va.i32();
        i++;
        if (width < 0) {
          flags += '-';
          width = -width;
        }
      } else {
        while (i < fmt.length && fmt[i] >= '0' && fmt[i] <= '9') {
          width = width * 10 + (fmt.charCodeAt(i++) - 48);
        }
      }
      let precision = -1;
      if (fmt[i] === '.') {
        i++;
        if (fmt[i] === '*') {
          precision = va.i32();
          i++;
        } else {
          precision = 0;
          while (i < fmt.length && fmt[i] >= '0' && fmt[i] <= '9') {
            precision = precision * 10 + (fmt.charCodeAt(i++) - 48);
          }
        }
        if (precision < 0) precision = -1;
      }
      let length = '';
      if (fmt.startsWith('hh', i)) {
        length = 'hh';
        i += 2;
      } else if (fmt.startsWith('ll', i)) {
        length = 'll';
        i += 2;
      } else if (i < fmt.length && 'hlzjtL'.includes(fmt[i])) {
        length = fmt[i++];
      }
      const conv = fmt[i++] ?? '';
      out += convert(conv, { flags, width, precision, length, va }, out.length);
    }
    return out;
  }

  function emitText(text, toErr) {
    const bytes = textEncoder.encode(text);
    (toErr ? emitErr : emitOut)(bytes);
    return bytes.length;
  }

  function printf(fmt, va) {
    return emitText(formatString(fmt, va), false);
  }
  function fprintf(stream, fmt, va) {
    return streamWriteText(stream, formatString(fmt, va));
  }
  function sprintf(dest, fmt, va) {
    const bytes = textEncoder.encode(formatString(fmt, va));
    return writeCStringBytes(dest, bytes);
  }
  function snprintf(dest, size, fmt, va) {
    const bytes = textEncoder.encode(formatString(fmt, va));
    if (size > 0) {
      const n = Math.min(bytes.length, size - 1);
      writeBytes(dest, bytes.subarray(0, n));
      u8()[dest + n] = 0;
    }
    return bytes.length;
  }
  // ---------------------------------------------------------------
  // Streams. The standard streams (handles 0/1/2) are served
  // here; every other handle belongs to the file layer
  // (runtime-shims-files.mjs), which the caller composes into
  // this set by passing its factory as options
  // .fileShimsFactory. Without a factory the set has no file
  // functions at all — the standalone product path runs this
  // form, so its import graph never reaches the file layer
  // and a bundle built for it carries no file machinery
  // (round 134). The stream helpers below delegate file
  // handles to the composed layer's streamOps; the stdio
  // functions built on them (fread, fgetc, fgets, fwrite,
  // fputs, putc) work for both kinds of handle through that
  // delegation.
  // ---------------------------------------------------------------
  let stdinEof = false;
  let fileStreamOps = null;
  const fileShims = typeof options.fileShimsFactory === 'function'
    ? options.fileShimsFactory({
      u8, dv, readU32, writeU32, readBytes, writeBytes,
      readCString, writeCStringBytes, setErrno, ERRNO,
      malloc, free, rawMalloc,
      fileSystem: options.fileSystem,
      isStdinEof: () => stdinEof,
      setStdinEof: (v) => { stdinEof = v; },
    })
    : null;
  if (fileShims) fileStreamOps = fileShims.streamOps;

  function streamGetByte(handle) {
    if (handle === 0) {
      const data = stdinRead(1);
      if (!data.length) stdinEof = true;
      return data.length ? data[0] : -1;
    }
    return fileStreamOps ? fileStreamOps.getByte(handle) : -1;
  }

  function streamUnget(handle, c) {
    if (handle === 0) {
      pushback.push(c & 0xff);
      stdinEof = false;
      return;
    }
    if (fileStreamOps) fileStreamOps.unget(handle, c);
  }

  // Up to n bytes from a readable stream.
  function streamRead(handle, n) {
    if (handle === 0) {
      const data = stdinRead(n);
      if (data.length < n) stdinEof = true;
      return data;
    }
    return fileStreamOps
      ? fileStreamOps.read(handle, n) : new Uint8Array(0);
  }

  // Write bytes to a writable stream; returns the count written.
  function streamWrite(handle, bytes) {
    if (handle === 1) {
      emitOut(bytes);
      return bytes.length;
    }
    if (handle === 2) {
      emitErr(bytes);
      return bytes.length;
    }
    return fileStreamOps ? fileStreamOps.write(handle, bytes) : 0;
  }

  function streamWriteText(handle, text) {
    return streamWrite(handle, textEncoder.encode(text));
  }

  // Stream state for the standard streams; the file layer's
  // versions of these four (composed over the core entries in
  // the env table) serve file handles as well. Writes in this
  // layer go through as they happen, so a flush is a no-op in
  // both forms.
  function feof(handle) {
    return handle === 0 && stdinEof ? 1 : 0;
  }

  function ferror(_handle) {
    return 0;
  }

  function clearerr(handle) {
    if (handle === 0) stdinEof = false;
  }

  function fflush(_handle) {
    return 0;
  }

  function puts(ptr) {
    return streamWriteText(1, readCString(ptr) + '\n') >= 0 ? 0 : -1;
  }
  function putchar(c) {
    streamWrite(1, Uint8Array.of(c & 0xff));
    return c;
  }
  function fputs(ptr, stream) {
    const bytes = textEncoder.encode(readCString(ptr));
    return streamWrite(stream, bytes) === bytes.length ? 0 : -1;
  }
  function putc(c, stream) {
    return streamWrite(stream, Uint8Array.of(c & 0xff)) === 1 ? c : -1;
  }
  function fwrite(ptr, size, nmemb, stream) {
    const total = size * nmemb;
    if (total === 0) return 0;
    const written = streamWrite(stream, readBytes(ptr, total));
    return Math.floor(written / size);
  }
  function fread(ptr, size, nmemb, stream) {
    if (size === 0 || nmemb === 0) return 0;
    const data = streamRead(stream, size * nmemb);
    if (data.length) writeBytes(ptr, data);
    return Math.floor(data.length / size);
  }
  function fgetc(stream) {
    return streamGetByte(stream);
  }
  function ungetc(c, stream) {
    if (c < 0) return -1;
    streamUnget(stream, c);
    return c;
  }
  function fgets(s, size, stream) {
    if (size <= 0) return 0;
    if (size === 1) {
      u8()[s] = 0;
      return s;
    }
    const bytes = [];
    while (bytes.length < size - 1) {
      const c = streamGetByte(stream);
      if (c < 0) break;
      bytes.push(c);
      if (c === 0x0a) break;
    }
    if (bytes.length === 0) return 0;
    writeBytes(s, Uint8Array.from(bytes));
    u8()[s + bytes.length] = 0;
    return s;
  }

  // __assert_fail: the <assert.h> failure path — the message
  // to stderr, then abort.
  function __assert_fail(assertion, file, line) {
    streamWriteText(2, `assertion failed: ${readCString(assertion)} ` +
      `(${readCString(file)}:${line | 0})\n`);
    abort();
  }

  // Buffering control. Writes in this layer go through to the
  // backing store as they happen, so every stream is effectively
  // unbuffered whatever mode is requested: setvbuf records the
  // requested mode and buffer on the stream and reports success,
  // and output is visible to other readers immediately in all
  // modes. No mode makes output wait for a flush.
  function setvbuf(stream, buf, mode, size) {
    if (stream >= 0 && stream <= 2) return 0;
    if (fileStreamOps && fileStreamOps.noteBuffer(stream, buf, mode, size)) {
      return 0;
    }
    setErrno(ERRNO.EBADF);
    return -1;
  }
  function setbuf(stream, buf) {
    // _IOFBF is 0 and _IONBF is 2, the values stdio.h publishes;
    // a null buffer means no buffering, a non-null one full
    // buffering with a BUFSIZ (1024) caller buffer.
    return setvbuf(stream, buf, buf ? 0 : 2, buf ? 1024 : 0);
  }

  // __errno_location: the accessor behind <errno.h>'s errno
  // macro, under the same name glibc publishes. Allocates the
  // error-number cell in the process's memory on first use
  // (see the error number state block above), seeded with the
  // code recorded so far, and returns its address.
  function __errno_location() {
    if (!errnoState.cell) {
      errnoState.cell = rawMalloc(4);
      if (errnoState.cell) writeU32(errnoState.cell, errnoState.value);
    }
    return errnoState.cell;
  }

  // perror: report the error number for the most recent failed
  // call on the error stream, in the standard form
  // "<s>: <message>" (or just the message for a null or empty
  // prefix). Once the errno cell exists it is authoritative:
  // guest code may have stored through errno since the failure.
  function perror(sPtr) {
    const prefix = sPtr ? readCString(sPtr) : '';
    if (errnoState.cell) errnoState.value = readU32(errnoState.cell);
    const text = (prefix ? `${prefix}: ` : '') + strerrorText(errnoState.value) + '\n';
    streamWriteText(2, text);
  }

  // __h_errno_location: the accessor behind <netdb.h>'s
  // h_errno macro, under the same name glibc publishes. The
  // resolver counterpart of __errno_location: allocates the
  // cell in the process's memory on first use, seeded with
  // the code recorded so far, and returns its address.
  function __h_errno_location() {
    if (!hErrnoState.cell) {
      hErrnoState.cell = rawMalloc(4);
      if (hErrnoState.cell) writeU32(hErrnoState.cell, hErrnoState.value);
    }
    return hErrnoState.cell;
  }

  // herror: perror's resolver twin — report the resolver
  // error number for the most recent failed resolver call on
  // the error stream, in the standard form. Once the h_errno
  // cell exists it is authoritative, as with perror.
  function herror(sPtr) {
    const prefix = sPtr ? readCString(sPtr) : '';
    if (hErrnoState.cell) hErrnoState.value = readU32(hErrnoState.cell);
    const text = (prefix ? `${prefix}: ` : '') + hstrerrorText(hErrnoState.value) + '\n';
    streamWriteText(2, text);
  }

  // ---------------------------------------------------------------
  // scanf family: the mirror of the printf formatter. The input
  // source is stdin, an open file, or a guest string (sscanf);
  // every conversion consumes one pointer argument from the
  // va_list area and stores through it. Supported conversions:
  // d i u x X o c s [ f e E g G a p n and %%, with field width,
  // assignment suppression (*) and the hh/h/l/ll/z/t/j/L length
  // modifiers (long is 32-bit and long double is double in this
  // target's ABI, as in the printf formatter).
  // ---------------------------------------------------------------
  function scanFrom(getByte, putBack, fmtPtr, vaPtr) {
    const fmt = readCString(fmtPtr);
    const va = makeVa(vaPtr);
    let assigned = 0;
    let consumed = 0;
    let inputEof = false;
    const held = [];
    const rd = () => {
      if (held.length) {
        consumed++;
        return held.pop();
      }
      const c = getByte();
      if (c < 0) inputEof = true;
      else consumed++;
      return c;
    };
    const un = (c) => {
      if (c >= 0) {
        held.push(c);
        consumed--;
      }
    };
    const pk = () => {
      const c = rd();
      if (c >= 0) un(c);
      return c;
    };
    const isWs = (c) => c === 0x20 || (c >= 0x09 && c <= 0x0d);
    // Returns false when input ends while skipping.
    const skipWs = () => {
      for (;;) {
        const c = rd();
        if (c < 0) return false;
        if (!isWs(c)) {
          un(c);
          return true;
        }
      }
    };
    const DIGITS = '0123456789abcdefghijklmnopqrstuvwxyz';
    function scanIntToken(conv, width) {
      // -> { value: BigInt } | { fail: 'input' | 'match' }
      let text = '';
      const room = () => width < 0 || text.length < width;
      if (room()) {
        const c = pk();
        if (c === 0x2b || c === 0x2d) text += String.fromCharCode(rd());
      }
      let radix = conv === 'x' || conv === 'X' ? 16
        : conv === 'o' ? 8 : conv === 'i' ? 0 : 10;
      if ((conv === 'x' || conv === 'X' || conv === 'i') && room()) {
        const a = pk();
        if (a === 0x30) {
          rd();
          text += '0';
          const b = room() ? pk() : -1;
          if (b === 0x78 || b === 0x58) {
            rd();
            const d = pk();
            if (d >= 0 && DIGITS.indexOf(String.fromCharCode(d).toLowerCase()) < 16 &&
                DIGITS.indexOf(String.fromCharCode(d).toLowerCase()) >= 0) {
              text += 'x';
              radix = 16;
            } else {
              un(b);
            }
          }
        }
      }
      if (radix === 0) {
        radix = text.includes('x') ? 16
          : text.replace(/^[+-]/, '').startsWith('0') ? 8 : 10;
      }
      let digits = 0;
      while (room()) {
        const c = pk();
        if (c < 0) break;
        const d = DIGITS.indexOf(String.fromCharCode(c).toLowerCase());
        if (d < 0 || d >= radix) break;
        // A leading '0' already taken as a prefix is itself a
        // digit for octal and decimal readings.
        text += String.fromCharCode(rd());
        digits++;
      }
      const digitText = text.replace(/^[+-]/, '').replace(/^0[xX]/, '');
      if (digitText.length === 0) {
        // Push back what was speculatively taken (sign, prefix),
        // in reverse read order.
        for (let i = text.length - 1; i >= 0; i--) un(text.charCodeAt(i));
        return { fail: inputEof && text.length === 0 ? 'input' : 'match' };
      }
      let v = 0n;
      const br = BigInt(radix);
      for (const ch of digitText) {
        v = v * br + BigInt(DIGITS.indexOf(ch.toLowerCase()));
      }
      if (text.startsWith('-')) v = -v;
      return { value: v };
    }
    function scanFloatToken(width) {
      let text = '';
      const room = () => width < 0 || text.length < width;
      if (room()) {
        const c = pk();
        if (c === 0x2b || c === 0x2d) text += String.fromCharCode(rd());
      }
      const word = (w) => {
        // Try to extend the token by the inf/nan word w; on a
        // mismatch this attempt's reads are rolled back.
        const base = text;
        let t = text;
        for (const ch of w) {
          if (!room()) return false;
          const c = pk();
          if (c < 0 || String.fromCharCode(c).toLowerCase() !== ch) {
            for (let i = t.length - 1; i >= base.length; i--) un(t.charCodeAt(i));
            return false;
          }
          t += String.fromCharCode(rd());
        }
        text = t;
        return true;
      };
      if (word('inf')) {
        if (!word('inity')) { /* plain "inf" stands */ }
        return { value: text.startsWith('-') ? -Infinity : Infinity };
      }
      if (word('nan')) return { value: NaN };
      let sawDigit = false;
      let sawDot = false;
      while (room()) {
        const c = pk();
        if (c < 0) break;
        if (c >= 0x30 && c <= 0x39) {
          text += String.fromCharCode(rd());
          sawDigit = true;
        } else if (c === 0x2e && !sawDot) {
          text += String.fromCharCode(rd());
          sawDot = true;
        } else break;
      }
      if (!sawDigit) {
        for (let i = text.length - 1; i >= 0; i--) un(text.charCodeAt(i));
        return { fail: inputEof && text.length === 0 ? 'input' : 'match' };
      }
      if (room()) {
        const c = pk();
        if (c === 0x65 || c === 0x45) {
          rd();
          let exp = 'e';
          if (room()) {
            const s = pk();
            if (s === 0x2b || s === 0x2d) exp += String.fromCharCode(rd());
          }
          let expDigits = '';
          while (room()) {
            const d = pk();
            if (d < 0x30 || d > 0x39) break;
            expDigits += String.fromCharCode(rd());
          }
          if (expDigits) text += exp + expDigits;
          else {
            // No exponent digits: the 'e' and sign are not ours.
            const tail = exp.slice(1);
            for (let i = tail.length - 1; i >= 0; i--) un(tail.charCodeAt(i));
            un(c);
          }
        }
      }
      return { value: parseFloat(text) };
    }
    function storeInt(ptr, value, length) {
      if (length === 'll' || length === 'j') {
        dv().setBigInt64(ptr, value, true);
      } else if (length === 'hh') {
        u8()[ptr] = Number(value & 0xffn);
      } else if (length === 'h') {
        dv().setInt16(ptr, Number(BigInt.asIntN(16, value)), true);
      } else {
        dv().setInt32(ptr, Number(BigInt.asIntN(32, value)), true);
      }
    }

    let result = null; // null: still scanning
    let i = 0;
    while (i < fmt.length && result === null) {
      const fc = fmt[i];
      if (isWs(fc.charCodeAt(0))) {
        while (i < fmt.length && isWs(fmt.charCodeAt(i))) i++;
        if (!skipWs()) {
          result = assigned > 0 ? assigned : -1;
        }
        continue;
      }
      if (fc !== '%') {
        const c = rd();
        if (c < 0) result = assigned > 0 ? assigned : -1;
        else if (c !== fc.charCodeAt(0)) {
          un(c);
          result = assigned;
        }
        i++;
        continue;
      }
      i++;
      if (fmt[i] === '%') {
        const c = rd();
        if (c < 0) result = assigned > 0 ? assigned : -1;
        else if (c !== 0x25) {
          un(c);
          result = assigned;
        }
        i++;
        continue;
      }
      let suppress = false;
      if (fmt[i] === '*') {
        suppress = true;
        i++;
      }
      let width = -1;
      if (i < fmt.length && fmt[i] >= '0' && fmt[i] <= '9') {
        width = 0;
        while (i < fmt.length && fmt[i] >= '0' && fmt[i] <= '9') {
          width = width * 10 + (fmt.charCodeAt(i++) - 48);
        }
      }
      let length = '';
      if (fmt.startsWith('hh', i)) { length = 'hh'; i += 2; }
      else if (fmt.startsWith('ll', i)) { length = 'll'; i += 2; }
      else if (i < fmt.length && 'hlzjtL'.includes(fmt[i])) length = fmt[i++];
      const conv = fmt[i++] ?? '';
      const argPtr = suppress || conv === '%' ? 0 : va.i32();
      const fail = (kind) => {
        result = kind === 'input' && assigned === 0 ? -1 : assigned;
      };
      switch (conv) {
        case 'd':
        case 'i':
        case 'u':
        case 'x':
        case 'X':
        case 'o': {
          if (!skipWs()) { fail('input'); break; }
          const r = scanIntToken(conv === 'd' || conv === 'u' ? 'd' : conv, width);
          if (r.fail) { fail(r.fail); break; }
          if (!suppress) {
            storeInt(argPtr, r.value, length);
            assigned++;
          }
          break;
        }
        case 'f':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
        case 'a':
        case 'A': {
          if (!skipWs()) { fail('input'); break; }
          const r = scanFloatToken(width);
          if (r.fail) { fail(r.fail); break; }
          if (!suppress) {
            if (length === 'l' || length === 'L') {
              dv().setFloat64(argPtr, r.value, true);
            } else {
              dv().setFloat32(argPtr, Math.fround(r.value), true);
            }
            assigned++;
          }
          break;
        }
        case 'c': {
          const want = width < 0 ? 1 : width;
          const bytes = [];
          while (bytes.length < want) {
            const c = rd();
            if (c < 0) break;
            bytes.push(c);
          }
          if (bytes.length === 0) { fail('input'); break; }
          if (!suppress) {
            writeBytes(argPtr, Uint8Array.from(bytes));
            assigned++;
          }
          break;
        }
        case 's': {
          if (!skipWs()) { fail('input'); break; }
          const bytes = [];
          while (width < 0 || bytes.length < width) {
            const c = pk();
            if (c < 0 || isWs(c)) break;
            bytes.push(rd());
          }
          if (bytes.length === 0) { fail(inputEof ? 'input' : 'match'); break; }
          if (!suppress) {
            writeBytes(argPtr, Uint8Array.from(bytes));
            u8()[argPtr + bytes.length] = 0;
            assigned++;
          }
          break;
        }
        case '[': {
          let negate = false;
          if (fmt[i] === '^') {
            negate = true;
            i++;
          }
          const set = new Set();
          let first = true;
          while (i < fmt.length && (fmt[i] !== ']' || first)) {
            first = false;
            if (fmt[i + 1] === '-' && fmt[i + 2] !== undefined && fmt[i + 2] !== ']') {
              const lo = fmt.charCodeAt(i);
              const hi = fmt.charCodeAt(i + 2);
              for (let c = lo; c <= hi; c++) set.add(c);
              i += 3;
            } else {
              set.add(fmt.charCodeAt(i));
              i++;
            }
          }
          i++; // the ']'
          const bytes = [];
          while (width < 0 || bytes.length < width) {
            const c = pk();
            if (c < 0) break;
            if (set.has(c) === negate) break;
            bytes.push(rd());
          }
          if (bytes.length === 0) { fail(inputEof ? 'input' : 'match'); break; }
          if (!suppress) {
            writeBytes(argPtr, Uint8Array.from(bytes));
            u8()[argPtr + bytes.length] = 0;
            assigned++;
          }
          break;
        }
        case 'p': {
          if (!skipWs()) { fail('input'); break; }
          const r = scanIntToken('x', width);
          if (r.fail) { fail(r.fail); break; }
          if (!suppress) {
            dv().setInt32(argPtr, Number(BigInt.asIntN(32, r.value)), true);
            assigned++;
          }
          break;
        }
        case 'n': {
          if (!suppress) storeInt(argPtr, BigInt(consumed), length);
          break;
        }
        default:
          result = assigned;
          break;
      }
    }
    // Hand back any lookahead char this call did not consume.
    for (let k = 0; k < held.length; k++) putBack(held[k]);
    return result === null ? assigned : result;
  }

  function scanf(fmt, va) {
    return scanFrom(() => streamGetByte(0), (c) => streamUnget(0, c), fmt, va);
  }
  function fscanf(stream, fmt, va) {
    return scanFrom(
      () => streamGetByte(stream), (c) => streamUnget(stream, c), fmt, va);
  }
  function sscanf(str, fmt, va) {
    let idx = 0;
    const get = () => {
      const c = u8()[str + idx];
      if (c === 0) return -1;
      idx++;
      return c;
    };
    return scanFrom(get, () => {}, fmt, va);
  }

  // ---------------------------------------------------------------
  // math: the full <math.h> surface. The header declares the
  // C99 functions in double, float and long double forms (171
  // functions). In this target's ABI long double is double —
  // sizeof(long double) is 8 and the compiler emits f64
  // signatures for the l forms — so the l forms share the double
  // implementations under their own names. The f forms run the
  // double implementation and round the result with
  // Math.fround, the float rounding an f32 return carries.
  // Where JS Math has the function it is the base; the rest are
  // implemented here, each with its precision stated where it is
  // defined.
  // ---------------------------------------------------------------
  const f64view = new DataView(new ArrayBuffer(8));
  const f64Bits = (x) => {
    f64view.setFloat64(0, x, true);
    return f64view.getBigUint64(0, true);
  };
  const bitsToF64 = (b) => {
    f64view.setBigUint64(0, b, true);
    return f64view.getFloat64(0, true);
  };
  const f32Bits = (x) => {
    f64view.setFloat32(0, x, true);
    return f64view.getUint32(0, true);
  };
  const bitsToF32 = (b) => {
    f64view.setUint32(0, b >>> 0, true);
    return f64view.getFloat32(0, true);
  };
  const F64_SIGN = 1n << 63n;
  const F64_FRAC = (1n << 52n) - 1n;

  // Split a finite double: value = (neg ? -1 : 1) * sig * 2^exp
  // with sig a 53-bit integer (subnormals are normalized up).
  function decomposeF64(x) {
    const bits = f64Bits(x);
    const neg = (bits & F64_SIGN) !== 0n;
    const be = Number((bits >> 52n) & 0x7ffn);
    const frac = bits & F64_FRAC;
    if (be !== 0) return { neg, sig: frac | (1n << 52n), exp: be - 1075 };
    if (frac === 0n) return { neg, sig: 0n, exp: 0 };
    let sig = frac;
    let shift = 0;
    while ((sig & (1n << 52n)) === 0n) {
      sig <<= 1n;
      shift++;
    }
    return { neg, sig, exp: -1074 - shift };
  }

  // The double nearest to (neg ? -1 : 1) * sig * 2^exp, rounding
  // to nearest, ties to even, with gradual underflow and overflow
  // to infinity. Exact whenever the value is representable, so
  // scalbn/ldexp, frexp-based results and the integer-exact
  // remainder and fma built on it carry no rounding error of
  // their own.
  function composeF64(neg, sig, exp) {
    if (sig === 0n) return neg ? -0 : 0;
    let bits = sig.toString(2).length;
    if (bits > 53) {
      const drop = BigInt(bits - 53);
      const dropped = sig & ((1n << drop) - 1n);
      const half = 1n << (drop - 1n);
      sig >>= drop;
      exp += bits - 53;
      if (dropped > half || (dropped === half && (sig & 1n) === 1n)) {
        sig += 1n;
        if (sig === (1n << 53n)) {
          sig >>= 1n;
          exp += 1;
        }
      }
      bits = 53;
    }
    const topExp = exp + bits - 1;
    if (topExp > 1023) return neg ? -Infinity : Infinity;
    const sign = neg ? F64_SIGN : 0n;
    if (topExp >= -1022) {
      const s = sig << BigInt(53 - bits);
      return bitsToF64(sign | (BigInt(topExp + 1023) << 52n) | (s & F64_FRAC));
    }
    // Subnormal grid: units of 2^-1074. A rounded result of
    // exactly 2^52 units is the smallest normal, whose bit
    // pattern is the integer 2^52 in the low field, so the same
    // expression covers it.
    const sh = exp + 1074;
    let units;
    if (sh >= 0) {
      units = sig << BigInt(sh);
    } else if (-sh > bits) {
      // The value is below half the smallest subnormal unit
      // (the exactly-half case is a tie to the even unit 0):
      // it rounds to zero. This also keeps an extreme exponent
      // (scalbn with a huge count) from building a huge BigInt.
      units = 0n;
    } else {
      const drop = BigInt(-sh);
      const dropped = sig & ((1n << drop) - 1n);
      const half = 1n << (drop - 1n);
      units = sig >> drop;
      if (dropped > half || (dropped === half && (units & 1n) === 1n)) units += 1n;
    }
    return bitsToF64(sign | units);
  }

  // The float counterpart of composeF64 (24-bit significand).
  function composeF32(neg, sig, exp) {
    if (sig === 0n) return neg ? -0 : 0;
    let bits = sig.toString(2).length;
    if (bits > 24) {
      const drop = BigInt(bits - 24);
      const dropped = sig & ((1n << drop) - 1n);
      const half = 1n << (drop - 1n);
      sig >>= drop;
      exp += bits - 24;
      if (dropped > half || (dropped === half && (sig & 1n) === 1n)) {
        sig += 1n;
        if (sig === (1n << 24n)) {
          sig >>= 1n;
          exp += 1;
        }
      }
      bits = 24;
    }
    const topExp = exp + bits - 1;
    if (topExp > 127) return neg ? -Infinity : Infinity;
    const sign = neg ? 0x80000000 : 0;
    if (topExp >= -126) {
      const s = Number(sig << BigInt(24 - bits));
      return bitsToF32((sign | ((topExp + 127) << 23) | (s & 0x7fffff)) >>> 0);
    }
    const sh = exp + 149;
    let units;
    if (sh >= 0) {
      units = sig << BigInt(sh);
    } else if (-sh > bits) {
      units = 0n;
    } else {
      const drop = BigInt(-sh);
      const dropped = sig & ((1n << drop) - 1n);
      const half = 1n << (drop - 1n);
      units = sig >> drop;
      if (dropped > half || (dropped === half && (units & 1n) === 1n)) units += 1n;
    }
    return bitsToF32((sign | Number(units)) >>> 0);
  }

  // frexp: mantissa in [0.5, 1) and the exponent, both exact.
  function frexpCore(x) {
    if (x === 0 || !Number.isFinite(x)) return [x, 0];
    const d = decomposeF64(x);
    const m = (d.neg ? -1 : 1) * Number(d.sig) * 2 ** -53;
    return [m, d.exp + 53];
  }
  function frexp(x, eptr) {
    const [m, e] = frexpCore(x);
    dv().setInt32(eptr, e, true);
    return m;
  }
  function frexpf(x, eptr) {
    const [m, e] = frexpCore(x);
    dv().setInt32(eptr, e, true);
    return Math.fround(m);
  }

  // ilogb/logb: FP_ILOGB0 and FP_ILOGBNAN are the values the
  // header publishes (INT_MIN and INT_MAX).
  function ilogbImpl(x) {
    if (Number.isNaN(x)) return 2147483647;
    if (x === 0) return -2147483647 - 1;
    if (!Number.isFinite(x)) return 2147483647;
    return decomposeF64(x).exp + 52;
  }
  function logbImpl(x) {
    if (Number.isNaN(x)) return NaN;
    if (x === 0) return -Infinity;
    if (!Number.isFinite(x)) return Infinity;
    return ilogbImpl(x);
  }

  // scalbn/ldexp (and scalbln, whose long argument is 32-bit in
  // this ABI): exact, via decompose/compose.
  function scalbnImpl(x, n) {
    if (x === 0 || !Number.isFinite(x) || n === 0) return x;
    const d = decomposeF64(x);
    return composeF64(d.neg, d.sig, d.exp + n);
  }

  // exp2: exact on the bit grid for integer exponents in range
  // (the common case and the one a rounded pow could in
  // principle miss); other arguments go through Math.pow.
  function exp2Impl(x) {
    if (Number.isInteger(x) && x >= -1074 && x <= 1023) {
      if (x >= -1022) return bitsToF64(BigInt(x + 1023) << 52n);
      return bitsToF64(1n << BigInt(x + 1074));
    }
    return Math.pow(2, x);
  }

  // pow: the C special cases JS Math.pow does not reproduce —
  // pow(x, +-0) is 1 for every x including NaN, pow(1, y) is 1
  // for every y including NaN, pow(-1, +-inf) is 1.
  function powImpl(x, y) {
    if (y === 0) return 1;
    if (x === 1) return 1;
    if (x === -1 && !Number.isFinite(y) && !Number.isNaN(y)) return 1;
    return Math.pow(x, y);
  }

  const TWO_POW_52 = 4503599627370496;
  // Round to an integer value, ties to even — the only rounding
  // direction this layer has. Adding 2^52 puts the value on the
  // integer grid under the hardware's round-to-nearest-even;
  // magnitudes at or above 2^52 are already integral.
  function rintImpl(x) {
    if (!Number.isFinite(x) || x === 0) return x;
    const ax = Math.abs(x);
    if (ax >= TWO_POW_52) return x;
    const r = (ax + TWO_POW_52) - TWO_POW_52;
    return x < 0 ? -r : r;
  }
  // C round: halfway cases away from zero. Math.round alone
  // rounds halfway cases toward +infinity, which is wrong for
  // negative arguments, so the sign is applied outside.
  function roundImpl(x) {
    if (!Number.isFinite(x) || x === 0) return x;
    const r = Math.round(Math.abs(x));
    return x < 0 ? -r : r;
  }
  // lrint/lround outside long's range are unspecified in C;
  // this layer saturates the way the wasm saturating
  // float-to-int conversions do, with NaN converting to 0.
  function toLongSat(x) {
    if (Number.isNaN(x)) return 0;
    if (x >= 2147483648) return 2147483647;
    if (x < -2147483648) return -2147483647 - 1;
    return x | 0;
  }
  function toLLongSat(x) {
    if (Number.isNaN(x)) return 0n;
    if (x >= 9223372036854775808) return 9223372036854775807n;
    if (x < -9223372036854775808) return -9223372036854775808n;
    return BigInt(x);
  }

  // modf: the split is exact — the fractional part's bits are a
  // subset of the argument's.
  function modfCore(x) {
    if (Number.isNaN(x)) return [NaN, NaN];
    if (!Number.isFinite(x)) return [x < 0 ? -0 : 0, x];
    // Both parts of a zero argument are the signed zero itself;
    // x - trunc(x) would turn -0 into +0.
    if (x === 0) return [x, x];
    const ip = Math.trunc(x);
    return [x - ip, ip];
  }
  function modf(x, iptr) {
    const [frac, ip] = modfCore(x);
    dv().setFloat64(iptr, ip, true);
    return frac;
  }
  function modff(x, iptr) {
    const [frac, ip] = modfCore(x);
    dv().setFloat32(iptr, Math.fround(ip), true);
    return Math.fround(frac);
  }

  // IEEE 754 remainder, computed exactly: both operands are
  // decomposed to integer significands over a common exponent
  // and the quotient is rounded to nearest, ties to even, in
  // BigInt arithmetic. The mathematical remainder of two doubles
  // is always representable, so the result is exact. remquo
  // additionally stores the low 32 bits of the signed quotient,
  // the same truncation the platform libraries store.
  function remainderCore(x, y) {
    const dx = decomposeF64(x);
    const dy = decomposeF64(y);
    const e = Math.min(dx.exp, dy.exp);
    const X = dx.sig << BigInt(dx.exp - e);
    const Y = dy.sig << BigInt(dy.exp - e);
    let q = X / Y;
    const rem = X % Y;
    const twice = rem * 2n;
    if (twice > Y || (twice === Y && (q & 1n) === 1n)) q += 1n;
    const rInt = X - q * Y;
    // r = x - q*y with signed operands: on magnitudes that is
    // (-1)^dx.neg * rInt, so the result sign is dx.neg XOR the
    // sign of rInt (which is negative when the quotient rounded
    // away from zero past the half point).
    const r = composeF64(dx.neg !== (rInt < 0n), rInt < 0n ? -rInt : rInt, e);
    return [r, dx.neg !== dy.neg ? -q : q];
  }
  function remainderImpl(x, y) {
    if (Number.isNaN(x) || Number.isNaN(y)) return NaN;
    if (!Number.isFinite(x) || y === 0) return NaN;
    if (!Number.isFinite(y) || x === 0) return x;
    return remainderCore(x, y)[0];
  }
  function remquoImpl(x, y, qptr) {
    if (Number.isNaN(x) || Number.isNaN(y) || !Number.isFinite(x) || y === 0) return NaN;
    if (!Number.isFinite(y) || x === 0) {
      dv().setInt32(qptr, 0, true);
      return x;
    }
    const [r, n] = remainderCore(x, y);
    dv().setInt32(qptr, Number(BigInt.asIntN(32, n)), true);
    return r;
  }
  function remquofImpl(x, y, qptr) {
    return Math.fround(remquoImpl(x, y, qptr));
  }

  // nextafter: one step on the sign-magnitude bit grid.
  function nextafterImpl(x, y) {
    if (Number.isNaN(x) || Number.isNaN(y)) return NaN;
    if (x === y) return y;
    if (x === 0) return bitsToF64((f64Bits(y) & F64_SIGN) | 1n);
    let b = f64Bits(x);
    const up = y > x;
    if ((b & F64_SIGN) === 0n) b += up ? 1n : -1n;
    else b += up ? -1n : 1n;
    return bitsToF64(b);
  }
  function nextafterfImpl(x, y) {
    if (Number.isNaN(x) || Number.isNaN(y)) return NaN;
    if (x === y) return Math.fround(y);
    if (x === 0) return bitsToF32(((f32Bits(y) & 0x80000000) | 1) >>> 0);
    let b = f32Bits(x);
    const up = y > x;
    if ((b & 0x80000000) === 0) b += up ? 1 : -1;
    else b += up ? -1 : 1;
    return bitsToF32(b >>> 0);
  }

  function copysignImpl(x, y) {
    return bitsToF64((f64Bits(x) & ~F64_SIGN) | (f64Bits(y) & F64_SIGN));
  }
  function copysignfImpl(x, y) {
    return bitsToF32(((f32Bits(x) & 0x7fffffff) | (f32Bits(y) & 0x80000000)) >>> 0);
  }

  // fmax/fmin: a NaN operand yields the other operand (the C
  // semantics; Math.max/min would propagate the NaN). Signed
  // zeros keep Math.max/min's ordering, +0 above -0.
  function fmaxImpl(a, b) {
    if (Number.isNaN(a)) return b;
    if (Number.isNaN(b)) return a;
    return Math.max(a, b);
  }
  function fminImpl(a, b) {
    if (Number.isNaN(a)) return b;
    if (Number.isNaN(b)) return a;
    return Math.min(a, b);
  }
  function fdimImpl(a, b) {
    if (Number.isNaN(a) || Number.isNaN(b)) return NaN;
    return a > b ? a - b : 0;
  }

  // fma, correctly rounded: the exact product and the exact sum
  // are formed in BigInt arithmetic over the decomposed operands
  // and rounded once by composeF64/composeF32. The zero-product
  // and infinite cases follow the C rules directly.
  function fmaExact(x, y, z, decompose, compose) {
    const dx = decompose(x);
    const dy = decompose(y);
    const dz = decompose(z);
    const pSig = dx.sig * dy.sig;
    const pExp = dx.exp + dy.exp;
    const e = Math.min(pExp, dz.exp);
    let total = pSig << BigInt(pExp - e);
    if (dx.neg !== dy.neg) total = -total;
    let zTerm = dz.sig << BigInt(dz.exp - e);
    if (dz.neg) zTerm = -zTerm;
    total += zTerm;
    const neg = total < 0n;
    return compose(neg, neg ? -total : total, e);
  }
  function fmaImpl(x, y, z) {
    if (Number.isNaN(x) || Number.isNaN(y) || Number.isNaN(z)) return NaN;
    if (!Number.isFinite(x) || !Number.isFinite(y)) {
      const p = x * y;
      return Number.isNaN(p) ? NaN : p + z;
    }
    if (!Number.isFinite(z)) return z;
    if (x === 0 || y === 0) return x * y + z;
    if (z === 0) return x * y;
    return fmaExact(x, y, z, decomposeF64, composeF64);
  }
  // Split a float (held exactly in a double) on the float grid.
  function decomposeF32(x) {
    const bits = f32Bits(x);
    const neg = (bits & 0x80000000) !== 0;
    const be = (bits >> 23) & 0xff;
    const frac = BigInt(bits & 0x7fffff);
    if (be !== 0) return { neg, sig: frac | (1n << 23n), exp: be - 150 };
    if (frac === 0n) return { neg, sig: 0n, exp: 0 };
    let sig = frac;
    let shift = 0;
    while ((sig & (1n << 23n)) === 0n) {
      sig <<= 1n;
      shift++;
    }
    return { neg, sig, exp: -149 - shift };
  }
  function fmafImpl(x, y, z) {
    if (Number.isNaN(x) || Number.isNaN(y) || Number.isNaN(z)) return NaN;
    if (!Number.isFinite(x) || !Number.isFinite(y)) {
      const p = x * y;
      return Number.isNaN(p) ? NaN : Math.fround(p + z);
    }
    if (!Number.isFinite(z)) return Math.fround(z);
    if (x === 0 || y === 0) return Math.fround(x * y + z);
    if (z === 0) return Math.fround(x * y);
    return fmaExact(x, y, z, decomposeF32, composeF32);
  }

  // erf and erfc. For |x| <= 2.5 the error function is computed
  // from the confluent hypergeometric series
  //   erf(x) = (2x / sqrt(pi)) * e^(-x^2) * 1F1(1; 3/2; x^2),
  // whose terms are all of one sign, so no cancellation occurs.
  // For larger arguments erfc comes from the continued fraction
  // 7.1.14 of Abramowitz & Stegun,
  //   2 e^(x^2) int_x^inf e^(-t^2) dt
  //     = 1 / (x + (1/2) / (x + 1 / (x + (3/2) / (x + ...)))),
  // evaluated by Lentz's method, and erf is 1 - erfc. Measured
  // against the reference values in the math battery: erf
  // agrees to within 3 ulp; erfc to within a few ulp on the
  // series side of its crossover and about 13 ulp in the
  // fraction's range.
  const SQRT_PI = 1.772453850905516;
  function erfSeries(ax) {
    const z = ax * ax;
    let term = 1;
    let sum = 1;
    for (let k = 0; k < 300; k++) {
      term *= (2 * z) / (2 * k + 3);
      sum += term;
      if (term < sum * 1e-18) break;
    }
    return ((2 * ax) / SQRT_PI) * Math.exp(-z) * sum;
  }
  function erfcFraction(x) {
    // Lentz's method on b0 = 0, a1 = 1, b1 = x, then
    // a_n = (n - 1) / 2 and b_n = x for n >= 2.
    const TINY = 1e-300;
    let f = TINY;
    let c = TINY;
    let d = 0;
    for (let n = 1; n <= 1000; n++) {
      const a = n === 1 ? 1 : (n - 1) / 2;
      d = x + a * d;
      if (d === 0) d = TINY;
      d = 1 / d;
      c = x + a / c;
      if (c === 0) c = TINY;
      const delta = c * d;
      f *= delta;
      if (Math.abs(delta - 1) < 1e-17) break;
    }
    return (Math.exp(-x * x) / SQRT_PI) * f;
  }
  function erfImpl(x) {
    if (Number.isNaN(x)) return NaN;
    if (!Number.isFinite(x)) return x > 0 ? 1 : -1;
    const ax = Math.abs(x);
    // erf(6) already rounds to exactly 1 in double precision;
    // the cutoff also keeps the fraction's Lentz recurrence
    // away from arguments large enough to overflow it.
    if (ax >= 6) return x < 0 ? -1 : 1;
    const r = ax <= 2.5 ? erfSeries(ax) : 1 - erfcFraction(ax);
    return x < 0 ? -r : r;
  }
  function erfcImpl(x) {
    if (Number.isNaN(x)) return NaN;
    if (!Number.isFinite(x)) return x > 0 ? 0 : 2;
    if (x < 0) return 2 - erfcImpl(-x);
    // Past 27.5 the true value is below half the smallest
    // subnormal and rounds to zero.
    if (x >= 27.5) return 0;
    // The complement of the erf series loses precision to
    // cancellation as x grows (about 5000 ulp at 2.5), so the
    // continued fraction takes over at 0.75; it stays within
    // about 13 ulp of the exact value over its whole range,
    // while the series path below 0.75 is within a few ulp.
    return x < 0.75 ? 1 - erfSeries(x) : erfcFraction(x);
  }

  // The gamma functions, after Lanczos (g = 7, the nine
  // coefficients tabulated for that parameter in Numerical
  // Recipes and in the Lanczos approximation literature):
  // lgamma's absolute error is a few 1e-15 over the battery
  // grid. Negative arguments go through the reflection
  // formula, and tgamma is exp of the log form, so its
  // relative error grows with the log value's magnitude
  // (about 3e-13 at the top of the range).
  const LANCZOS = [
    0.99999999999980993, 676.5203681218851, -1259.1392167224028,
    771.32342877765313, -176.61502916214059, 12.507343278686905,
    -0.13857109526572012, 9.9843695780195716e-6, 1.5056327351493116e-7,
  ];
  const HALF_LOG_2PI = 0.9189385332046727;
  function logGammaAbs(x) {
    // log |Gamma(x)| for x not a non-positive integer.
    if (x !== 0 && Math.abs(x) < 1e-8) {
      // Near the pole at 0, Gamma(x) = 1/x - gamma + O(x).
      // The reflection path below cannot be used down here:
      // sin(pi*x) for a subnormal-scale x keeps only a few
      // significand bits, which the logarithm turns into a
      // gross absolute error.
      return -Math.log(Math.abs(x)) - 0.5772156649015329 * x;
    }
    if (x < 0.5) {
      return Math.log(Math.PI) -
        Math.log(Math.abs(Math.sin(Math.PI * x))) - logGammaAbs(1 - x);
    }
    const z = x - 1;
    let a = LANCZOS[0];
    for (let k = 1; k < LANCZOS.length; k++) a += LANCZOS[k] / (z + k);
    const t = z + 7.5;
    return HALF_LOG_2PI + (z + 0.5) * Math.log(t) - t + Math.log(a);
  }
  function lgammaImpl(x) {
    if (Number.isNaN(x)) return NaN;
    if (x === 0 || (Number.isInteger(x) && x < 0)) return Infinity;
    if (!Number.isFinite(x)) return Infinity;
    return logGammaAbs(x);
  }
  function tgammaImpl(x) {
    if (Number.isNaN(x)) return NaN;
    if (x === 0) return 1 / x;
    if (Number.isInteger(x) && x < 0) return NaN;
    if (!Number.isFinite(x)) return x > 0 ? Infinity : NaN;
    if (x < 0) {
      return Math.PI / (Math.sin(Math.PI * x) * Math.exp(logGammaAbs(1 - x)));
    }
    return Math.exp(logGammaAbs(x));
  }

  // nan(tagp): the payload is parsed the way strtoull with base
  // 0 parses it — 0x hexadecimal, leading-0 octal, else decimal;
  // an unparseable tag gives a plain quiet NaN.
  function nanPayload(tagPtr) {
    if (!tagPtr) return 0n;
    const t = readCString(tagPtr).replace(/^\s+/, '');
    try {
      if (/^0[xX][0-9a-fA-F]+$/.test(t)) return BigInt(t);
      if (/^0[0-7]+$/.test(t)) return BigInt(`0o${t.slice(1)}`);
      if (/^[0-9]+$/.test(t)) return BigInt(t);
    } catch {
      return 0n;
    }
    return 0n;
  }
  function nanImpl(tagPtr) {
    return bitsToF64(0x7ff8000000000000n | (nanPayload(tagPtr) & ((1n << 51n) - 1n)));
  }
  function nanfImpl(tagPtr) {
    return bitsToF32(0x7fc00000 | Number(nanPayload(tagPtr) & 0x3fffffn));
  }

  // The float forms of the value-returning functions: the double
  // implementation with the result rounded to float precision.
  const asF32 = (fn) => (...args) => Math.fround(fn(...args));

  // getenv: read the process environment this shim set was
  // created with (createProcess's env option, or runWasmModule's).
  // A present name's value is copied into the process's memory
  // once and the same pointer returned on every later call; an
  // absent name returns null. The environment does not change
  // over a run, so the copies never go stale.
  const processEnv = options.env ?? {};
  const getenvCache = new Map();
  function getenv(namePtr) {
    const name = readCString(namePtr);
    if (!Object.prototype.hasOwnProperty.call(processEnv, name)) return 0;
    let ptr = getenvCache.get(name);
    if (ptr === undefined) {
      const bytes = textEncoder.encode(String(processEnv[name]));
      ptr = rawMalloc(bytes.length + 1);
      if (!ptr) {
        setErrno(ERRNO.ENOMEM);
        return 0;
      }
      writeCStringBytes(ptr, bytes);
      getenvCache.set(name, ptr);
    }
    return ptr;
  }

  // system: there is no command processor in this process
  // model. The null query answers 0 — no processor available —
  // and any actual command fails with ENOSYS, the way a hosted
  // system without a shell reports it.
  function system(cmdPtr) {
    if (!cmdPtr) return 0;
    setErrno(ERRNO.ENOSYS);
    return -1;
  }

  // ---------------------------------------------------------------
  // Transport shims (tinyc_xport_*): the byte-stream socket
  // surface the wasm32 libcurl side unit is compiled against
  // (its socket / resolver calls are renamed to these entry
  // points at build time). The platform has no raw sockets:
  // underneath are its two channels, fetch for HTTP(S) and
  // WebSocket for WS(S), and TLS is the platform's, executed
  // by those channels — the library itself carries no TLS
  // backend and the https/wss schemes reach this layer as a
  // per-connection hint (tinyc_xport_hint: the URL scheme and
  // the transfer's FOLLOWLOCATION setting, neither of which
  // the byte stream carries).
  //
  // HTTP(S): the shim presents a socket. send() accumulates
  // the request (when the head carries Expect: 100-continue a
  // shim-synthesized 100 Continue is queued for recv at once);
  // the first recv(), or a poll() asking for readability, with
  // the request complete restores the URL from the hint
  // scheme, the connected authority and the request target and
  // issues the fetch — with redirect:'follow' when the hint
  // says the transfer follows locations (the platform then
  // follows and the library sees only the final response), and
  // redirect:'manual' otherwise. A manual redirect the
  // platform answers opaquely (status 0, no headers, no body)
  // is synthesized as a 302 response with an empty body and no
  // Location header: the status and the empty body are real,
  // the Location is not visible through the platform.
  // Response status line, headers and body stream back
  // through recv().
  //
  // WebSocket: the shim terminates the library's HTTP Upgrade
  // handshake itself (it opens the platform WebSocket with the
  // handshake's path and subprotocols and answers a synthetic
  // 101), then translates frames: send-side frames are
  // unmasked and reassembled into whole messages for the
  // platform; platform messages are reframed (FIN=1, the
  // message's text/binary opcode) for recv(). Ping frames the
  // library sends are dropped (the platform answers pings
  // itself and exposes no ping control); a close frame maps
  // to the platform close.
  //
  // Name resolution is synthetic: getaddrinfo records the
  // host in a table keyed by the synthetic address it hands
  // out, connect() recovers the host from the address, and
  // the real resolution happens inside the platform fetch /
  // WebSocket, by name.
  //
  // The operations that can wait on the platform (connect of
  // a WebSocket, recv, poll, select) are async functions: the
  // process loader supplies them to wasm modules wrapped in
  // WebAssembly.Suspending where JSPI exists, and the thread
  // workers reach them synchronously through the coordinator
  // (the net-request channel), so a caller always observes a
  // plain synchronous socket call. Each shim set owns one
  // transport state, which in a process is the coordinator's:
  // worker calls are forwarded to it, so the state is shared
  // by every context of the process.
  const X_EBADF = 9, X_EAGAIN = 11, X_EINVAL = 22, X_ENOMEM = 12,
    X_ECONNREFUSED = 111, X_ECONNRESET = 104, X_EPIPE = 32,
    X_ENOTCONN = 107;
  const AF_INET_X = 2, AF_INET6_X = 10;

  function makeByteQueue() {
    const chunks = [];
    let length = 0, off = 0;
    return {
      get length() { return length; },
      push(b) { if (b && b.length) { chunks.push(b); length += b.length; } },
      take(n) {
        const out = new Uint8Array(Math.min(n, length));
        let w = 0;
        while (w < out.length) {
          const c = chunks[0];
          const k = Math.min(c.length - off, out.length - w);
          out.set(c.subarray(off, off + k), w);
          w += k; length -= k; off += k;
          if (off >= c.length) { chunks.shift(); off = 0; }
        }
        return out;
      },
      drain() { return this.take(length); },
    };
  }

  const xport = {
    nextFd: 16,
    nextHostId: 1,
    hosts: new Map(),      // synthetic address key -> host name
    socks: new Map(),      // fd -> connection record
    hostent: null,         // reusable gethostbyname allocation
    gaiStrings: new Map(), // gai_strerror cache: code -> ptr
  };

  function xFail(code) { setErrno(code); return -1; }

  function parseIPv4(text) {
    const m = /^(\d+)\.(\d+)\.(\d+)\.(\d+)$/.exec(text);
    if (!m) return null;
    const b = m.slice(1).map(Number);
    return b.some((v) => v > 255) ? null : b;
  }

  function parseIPv6(text) {
    const halves = text.split('::');
    if (halves.length > 2) return null;
    const parseSide = (s) => {
      if (!s) return [];
      const out = [];
      for (const part of s.split(':')) {
        if (part.includes('.')) {
          const v4 = parseIPv4(part);
          if (!v4) return null;
          out.push((v4[0] << 8) | v4[1], (v4[2] << 8) | v4[3]);
        } else {
          if (!/^[0-9a-fA-F]{1,4}$/.test(part)) return null;
          out.push(parseInt(part, 16));
        }
      }
      return out;
    };
    const left = parseSide(halves[0]);
    const right = halves.length === 2 ? parseSide(halves[1]) : [];
    if (!left || !right) return null;
    let groups;
    if (halves.length === 2) {
      const missing = 8 - left.length - right.length;
      if (missing < 0) return null;
      groups = [...left, ...Array(missing).fill(0), ...right];
    } else {
      if (left.length !== 8) return null;
      groups = left;
    }
    const bytes = [];
    for (const g of groups) bytes.push(g >> 8, g & 255);
    return bytes;
  }

  function formatIPv6(bytes) {
    const groups = [];
    for (let i = 0; i < 16; i += 2) groups.push((bytes[i] << 8) | bytes[i + 1]);
    return groups.map((g) => g.toString(16)).join(':');
  }

  // The synthetic address for a host name: an address in
  // 10.201.0.0/16 (v4) or fd00::/16 (v6) whose low bits are
  // the table id. Literal addresses pass through unchanged and
  // are registered under themselves.
  function xSyntheticAddr(host, family) {
    if (family === AF_INET_X) {
      const lit = parseIPv4(host);
      if (lit) { xport.hosts.set(lit.join('.'), host); return lit; }
      const id = xport.nextHostId++;
      const bytes = [10, 201, (id >> 8) & 255, id & 255];
      xport.hosts.set(bytes.join('.'), host);
      return bytes;
    }
    const lit = parseIPv6(host);
    if (lit) { xport.hosts.set(lit.join(','), host); return lit; }
    const id = xport.nextHostId++;
    const bytes = [0xfd, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      (id >> 16) & 255, (id >> 8) & 255, id & 255, 0];
    xport.hosts.set(bytes.join(','), host);
    return bytes;
  }

  function xHostForAddr(family, bytes) {
    const key = family === AF_INET_X ? bytes.join('.') : bytes.join(',');
    const host = xport.hosts.get(key);
    if (host) return host;
    return family === AF_INET_X ? bytes.join('.') : formatIPv6(bytes);
  }

  function xWriteSockaddr(ptr, family, port, addrBytes) {
    const m = u8();
    const view = dv();
    view.setUint16(ptr, family, true);
    m[ptr + 2] = (port >> 8) & 255;
    m[ptr + 3] = port & 255;
    if (family === AF_INET_X) {
      m.set(addrBytes, ptr + 4);
      m.fill(0, ptr + 8, ptr + 16);
      return 16;
    }
    view.setUint32(ptr + 4, 0, true);
    m.set(addrBytes, ptr + 8);
    view.setUint32(ptr + 24, 0, true);
    return 28;
  }

  function tinyc_xport_getaddrinfo(nodePtr, servPtr, hintsPtr, resPtr) {
    const node = nodePtr ? readCString(nodePtr) : null;
    const serv = servPtr ? readCString(servPtr) : null;
    if (!node && !serv) return -2;               // EAI_NONAME
    let port = 0;
    if (serv) {
      if (/^\d+$/.test(serv)) port = Number(serv) & 0xffff;
      else port = { http: 80, https: 443, ws: 80, wss: 443 }[serv] ?? 0;
    }
    let flags = 0, family = 0, socktype = 0, protocol = 0;
    if (hintsPtr) {
      const view = dv();
      flags = view.getInt32(hintsPtr, true);
      family = view.getInt32(hintsPtr + 4, true);
      socktype = view.getInt32(hintsPtr + 8, true);
      protocol = view.getInt32(hintsPtr + 12, true);
    }
    const families = family === AF_INET6_X ? [AF_INET6_X]
      : family === AF_INET_X ? [AF_INET_X] : [AF_INET_X];
    let head = 0, tail = 0;
    for (const fam of families) {
      const addrBytes = xSyntheticAddr(node ?? '0.0.0.0', fam);
      const ai = rawMalloc(32);
      const sa = rawMalloc(fam === AF_INET_X ? 16 : 28);
      if (!ai || !sa) { if (ai) rawFree(ai); if (sa) rawFree(sa); return -10; }
      const addrlen = xWriteSockaddr(sa, fam, port, addrBytes);
      let canon = 0;
      if ((flags & 2) && !head && node) {         // AI_CANONNAME
        const bytes = textEncoder.encode(node);
        canon = rawMalloc(bytes.length + 1);
        if (canon) writeCStringBytes(canon, bytes);
      }
      const view = dv();
      view.setInt32(ai, flags, true);
      view.setInt32(ai + 4, fam, true);
      view.setInt32(ai + 8, socktype, true);
      view.setInt32(ai + 12, protocol, true);
      view.setUint32(ai + 16, addrlen, true);
      view.setUint32(ai + 20, canon, true);
      view.setUint32(ai + 24, sa, true);
      view.setUint32(ai + 28, 0, true);
      if (!head) head = ai; else writeU32(tail + 28, ai);
      tail = ai;
    }
    writeU32(resPtr, head);
    return 0;
  }

  function tinyc_xport_freeaddrinfo(ptr) {
    let cur = ptr;
    while (cur) {
      const view = dv();
      const next = view.getUint32(cur + 28, true);
      const sa = view.getUint32(cur + 24, true);
      const canon = view.getUint32(cur + 20, true);
      if (sa) rawFree(sa);
      if (canon) rawFree(canon);
      rawFree(cur);
      cur = next;
    }
  }

  function tinyc_xport_gethostbyname(namePtr) {
    const name = readCString(namePtr);
    if (xport.hostent) {
      for (const p of xport.hostent.ptrs) rawFree(p);
      xport.hostent = null;
    }
    const addrBytes = xSyntheticAddr(name, AF_INET_X);
    const alloc = (n) => { const p = rawMalloc(n); if (p) ptrs.push(p); return p; };
    const ptrs = [];
    const he = alloc(20);
    const nameCopy = alloc(name.length + 1);
    const aliases = alloc(4);
    const addr = alloc(4);
    const addrList = alloc(8);
    if (!he || !nameCopy || !aliases || !addr || !addrList) {
      // The one failure this resolver can report: the standard
      // leaves it in h_errno as the internal error (see errno,
      // which the allocation failure records as ENOMEM).
      setErrno(ERRNO.ENOMEM);
      setHErrno(H_ERRNO.NETDB_INTERNAL);
      return 0;
    }
    writeCStringBytes(nameCopy, textEncoder.encode(name));
    writeU32(aliases, 0);
    u8().set(addrBytes, addr);
    writeU32(addrList, addr);
    writeU32(addrList + 4, 0);
    const view = dv();
    view.setUint32(he, nameCopy, true);
    view.setUint32(he + 4, aliases, true);
    view.setInt32(he + 8, AF_INET_X, true);
    view.setInt32(he + 12, 4, true);
    view.setUint32(he + 16, addrList, true);
    xport.hostent = { ptrs };
    return he;
  }

  function tinyc_xport_gai_strerror(code) {
    let ptr = xport.gaiStrings.get(code);
    if (ptr) return ptr;
    const texts = {
      0: 'Success', '-2': 'Name or service not known',
      '-10': 'Memory allocation failure', '-11': 'System error',
    };
    const bytes = textEncoder.encode(texts[code] ?? `gai error ${code}`);
    ptr = rawMalloc(bytes.length + 1);
    if (ptr) writeCStringBytes(ptr, bytes);
    xport.gaiStrings.set(code, ptr);
    return ptr;
  }

  function xNewConn(fd, kind) {
    return {
      fd, kind, family: 0, type: 0, protocol: 0,
      scheme: null, follow: 0, host: null, port: 0,
      inQ: makeByteQueue(),          // stream bytes for recv
      // http state
      reqChunks: [], reqLen: 0, reqHeadLen: -1, reqDone: false,
      reqMethod: null, reqTarget: null, reqHeaders: null,
      reqBodyLen: -1, reqChunked: false,
      fetchState: 0, fetchPromise: null, fetchErr: 0,
      // websocket state
      ws: null, wsState: 0, hsChunks: [], hsLen: 0, hsDone: false,
      frameChunks: [], frameLen: 0, fragOp: 0, fragParts: null,
      msgQueue: [], wsWaiter: null,
      // socketpair state
      pairOut: null, pairState: null,
    };
  }

  function tinyc_xport_socket(family, type, protocol) {
    const fd = xport.nextFd++;
    const conn = xNewConn(fd, 'stream');
    conn.family = family; conn.type = type & 0xff; conn.protocol = protocol;
    xport.socks.set(fd, conn);
    return fd;
  }

  function tinyc_xport_socketpair(domain, type, protocol, svPtr) {
    const a = xNewConn(xport.nextFd++, 'pair');
    const b = xNewConn(xport.nextFd++, 'pair');
    const ab = makeByteQueue(), ba = makeByteQueue();
    const state = { aClosed: false, bClosed: false };
    a.family = b.family = domain;
    a.type = b.type = type & 0xff;
    a.inQ = ba; a.pairOut = ab; a.pairState = state; a.pairSide = 'a';
    b.inQ = ab; b.pairOut = ba; b.pairState = state; b.pairSide = 'b';
    xport.socks.set(a.fd, a);
    xport.socks.set(b.fd, b);
    writeU32(svPtr, a.fd);
    writeU32(svPtr + 4, b.fd);
    return 0;
  }

  function tinyc_xport_hint(fd, schemePtr, follow) {
    const conn = xport.socks.get(fd);
    if (!conn) return;
    conn.scheme = schemePtr ? readCString(schemePtr).toLowerCase() : null;
    conn.follow = follow | 0;
  }

  function tinyc_xport_connect(fd, addrPtr, addrLen) {
    const conn = xport.socks.get(fd);
    if (!conn) return xFail(X_EBADF);
    const m = u8();
    const family = dv().getUint16(addrPtr, true);
    const port = (m[addrPtr + 2] << 8) | m[addrPtr + 3];
    let host;
    if (family === AF_INET_X) {
      host = xHostForAddr(family, [...m.subarray(addrPtr + 4, addrPtr + 8)]);
    } else if (family === AF_INET6_X) {
      host = xHostForAddr(family, [...m.subarray(addrPtr + 8, addrPtr + 24)]);
    } else {
      return xFail(X_EINVAL);
    }
    conn.family = family;
    conn.host = host;
    conn.port = port;
    conn.kind = (conn.scheme === 'ws' || conn.scheme === 'wss') ? 'ws' : 'http';
    return 0;
  }

  // ---- HTTP over fetch ----

  const X_REASONS = {
    200: 'OK', 201: 'Created', 202: 'Accepted', 204: 'No Content',
    301: 'Moved Permanently', 302: 'Found', 303: 'See Other',
    304: 'Not Modified', 307: 'Temporary Redirect',
    308: 'Permanent Redirect', 400: 'Bad Request', 401: 'Unauthorized',
    403: 'Forbidden', 404: 'Not Found', 405: 'Method Not Allowed',
    500: 'Internal Server Error', 502: 'Bad Gateway',
    503: 'Service Unavailable',
  };

  function xHttpParseHead(conn) {
    const all = new Uint8Array(conn.reqLen);
    let w = 0;
    for (const c of conn.reqChunks) { all.set(c, w); w += c.length; }
    let idx = -1;
    for (let i = 0; i + 3 < all.length; i++) {
      if (all[i] === 13 && all[i + 1] === 10 && all[i + 2] === 13 && all[i + 3] === 10) { idx = i; break; }
    }
    if (idx < 0) return;
    conn.reqHeadLen = idx + 4;
    const headText = textDecoder.decode(all.subarray(0, idx));
    const lines = headText.split('\r\n');
    const parts = lines[0].split(' ');
    conn.reqMethod = parts[0] ?? 'GET';
    conn.reqTarget = parts[1] ?? '/';
    conn.reqHeaders = [];
    conn.reqBodyLen = 0;
    let expect100 = false;
    for (const line of lines.slice(1)) {
      const c = line.indexOf(':');
      if (c <= 0) continue;
      const name = line.slice(0, c).trim();
      const value = line.slice(c + 1).trim();
      const lower = name.toLowerCase();
      if (lower === 'content-length') conn.reqBodyLen = parseInt(value, 10) || 0;
      else if (lower === 'transfer-encoding' && /chunked/i.test(value)) conn.reqChunked = true;
      else if (lower === 'expect' && /100-continue/i.test(value)) expect100 = true;
      if (['host', 'content-length', 'connection', 'expect',
           'transfer-encoding'].includes(lower)) continue;
      conn.reqHeaders.push([name, value]);
    }
    if (expect100 && !conn.reqDone) {
      conn.inQ.push(textEncoder.encode('HTTP/1.1 100 Continue\r\n\r\n'));
    }
    xHttpMaybeDone(conn, all);
  }

  function xHttpBody(conn, all) {
    const body = all.subarray(conn.reqHeadLen);
    if (!conn.reqChunked) return body;
    const out = [];
    let pos = 0;
    for (;;) {
      let eol = -1;
      for (let i = pos; i + 1 < body.length; i++) {
        if (body[i] === 13 && body[i + 1] === 10) { eol = i; break; }
      }
      if (eol < 0) return null;
      const size = parseInt(textDecoder.decode(body.subarray(pos, eol)), 16);
      if (Number.isNaN(size)) return null;
      pos = eol + 2;
      if (size === 0) return new Uint8Array(out);
      if (pos + size > body.length) return null;
      for (let i = 0; i < size; i++) out.push(body[pos + i]);
      pos += size + 2;
    }
  }

  function xHttpMaybeDone(conn, all) {
    if (conn.reqHeadLen < 0 || conn.reqDone) return;
    const body = xHttpBody(conn, all);
    if (body === null) return;
    if (!conn.reqChunked && body.length < conn.reqBodyLen) return;
    conn.reqDone = true;
    conn.reqBody = conn.reqChunked ? body : body.subarray(0, conn.reqBodyLen);
  }

  function xHttpAuthority(conn) {
    const scheme = conn.scheme || 'http';
    const def = scheme === 'https' || scheme === 'wss' ? 443 : 80;
    let host = conn.host ?? '';
    if (host.includes(':') && !host.startsWith('[')) host = `[${host}]`;
    return conn.port && conn.port !== def ? `${host}:${conn.port}` : host;
  }

  function xStartFetch(conn) {
    if (conn.fetchState !== 0) return conn.fetchPromise;
    conn.fetchState = 1;
    conn.fetchPromise = (async () => {
      const scheme = conn.scheme || 'http';
      let url = conn.reqTarget;
      if (!/^[a-zA-Z][a-zA-Z0-9+.-]*:\/\//.test(url)) {
        url = `${scheme}://${xHttpAuthority(conn)}` +
          (url.startsWith('/') ? url : `/${url}`);
      }
      const init = { method: conn.reqMethod || 'GET' };
      if (conn.reqHeaders && conn.reqHeaders.length) init.headers = conn.reqHeaders;
      if (conn.reqBody && conn.reqBody.length &&
          init.method !== 'GET' && init.method !== 'HEAD') {
        init.body = conn.reqBody.slice();
      }
      init.redirect = conn.follow ? 'follow' : 'manual';
      try {
        const res = await fetch(url, init);
        if (res.type === 'opaque-redirect' || res.status === 0) {
          // An unfollowed redirect the platform will not show:
          // a 302 with an empty body and no Location header.
          conn.inQ.push(textEncoder.encode(
            'HTTP/1.1 302 Found\r\nContent-Length: 0\r\n\r\n'));
          conn.fetchState = 2;
          return;
        }
        const body = new Uint8Array(await res.arrayBuffer());
        const lines = [`HTTP/1.1 ${res.status} ` +
          `${res.statusText || X_REASONS[res.status] || ''}`];
        let hasLength = false;
        res.headers.forEach((v, k) => {
          const lower = k.toLowerCase();
          if (lower === 'transfer-encoding' || lower === 'content-encoding' ||
              lower === 'connection' || lower === 'keep-alive') return;
          if (lower === 'content-length') hasLength = true;
          lines.push(`${k}: ${v}`);
        });
        if (!hasLength) lines.push(`Content-Length: ${body.length}`);
        conn.inQ.push(textEncoder.encode(lines.join('\r\n') + '\r\n\r\n'));
        conn.inQ.push(body);
        conn.fetchState = 2;
      } catch (err) {
        conn.fetchState = 3;
        conn.fetchErr = err && (err.name === 'TimeoutError' || err.name === 'AbortError')
          ? 110 : X_ECONNREFUSED;
      }
    })();
    return conn.fetchPromise;
  }

  // ---- WebSocket frame translation ----

  function xSha1Base64(text) {
    // SHA-1 over the ASCII input, base64 of the digest: the
    // Sec-WebSocket-Accept computation. Implemented locally so
    // the handshake does not depend on SubtleCrypto's secure
    // context.
    const bytes = textEncoder.encode(text);
    const ml = bytes.length;
    const buf = new Uint8Array(((ml + 9 + 63) >> 6) << 6);
    buf.set(bytes);
    buf[ml] = 0x80;
    const view = new DataView(buf.buffer);
    view.setUint32(buf.length - 4, ml * 8, false);
    let h0 = 0x67452301, h1 = 0xefcdab89, h2 = 0x98badcfe,
      h3 = 0x10325476, h4 = 0xc3d2e1f0;
    const w = new Int32Array(80);
    const rotl = (x, n) => (x << n) | (x >>> (32 - n));
    for (let off = 0; off < buf.length; off += 64) {
      for (let i = 0; i < 16; i++) w[i] = view.getInt32(off + i * 4, false);
      for (let i = 16; i < 80; i++) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
      let a = h0, b = h1, c = h2, d = h3, e = h4;
      for (let i = 0; i < 80; i++) {
        let f, k;
        if (i < 20) { f = (b & c) | (~b & d); k = 0x5a827999; }
        else if (i < 40) { f = b ^ c ^ d; k = 0x6ed9eba1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc; }
        else { f = b ^ c ^ d; k = 0xca62c1d6; }
        const tmp = (rotl(a, 5) + f + e + k + w[i]) | 0;
        e = d; d = c; c = rotl(b, 30); b = a; a = tmp;
      }
      h0 = (h0 + a) | 0; h1 = (h1 + b) | 0; h2 = (h2 + c) | 0;
      h3 = (h3 + d) | 0; h4 = (h4 + e) | 0;
    }
    const digest = new Uint8Array(20);
    const dv2 = new DataView(digest.buffer);
    dv2.setInt32(0, h0, false); dv2.setInt32(4, h1, false);
    dv2.setInt32(8, h2, false); dv2.setInt32(12, h3, false);
    dv2.setInt32(16, h4, false);
    let bin = '';
    for (const b of digest) bin += String.fromCharCode(b);
    return btoa(bin);
  }

  function xWsDeliver(conn, opcode, payload) {
    if (!conn.ws || conn.wsState !== 2) return;
    try {
      if (opcode === 2) conn.ws.send(payload.slice());
      else conn.ws.send(textDecoder.decode(payload));
    } catch { /* the close path reports the failure */ }
  }

  function xWsFrames(conn) {
    for (;;) {
      let total = 0;
      for (const c of conn.frameChunks) total += c.length;
      if (total < 2) return;
      const all = new Uint8Array(total);
      let w = 0;
      for (const c of conn.frameChunks) { all.set(c, w); w += c.length; }
      const fin = (all[0] & 0x80) !== 0;
      const opcode = all[0] & 0x0f;
      const masked = (all[1] & 0x80) !== 0;
      let len = all[1] & 0x7f;
      let pos = 2;
      if (len === 126) {
        if (total < 4) return;
        len = (all[2] << 8) | all[3]; pos = 4;
      } else if (len === 127) {
        if (total < 10) return;
        len = 0;
        for (let i = 0; i < 8; i++) len = len * 256 + all[2 + i];
        pos = 10;
      }
      const maskAt = pos;
      if (masked) pos += 4;
      if (total < pos + len) return;
      const payload = all.slice(pos, pos + len);
      if (masked) {
        for (let i = 0; i < payload.length; i++) payload[i] ^= all[maskAt + (i & 3)];
      }
      const rest = all.slice(pos + len);
      conn.frameChunks = rest.length ? [rest] : [];
      if (opcode === 8) {                       // close
        try { conn.ws?.close(); } catch { /* already closed */ }
        conn.wsState = 3;
      } else if (opcode === 9 || opcode === 10) {
        // Ping is the platform's business; pongs need no answer.
      } else if (opcode === 0) {                // continuation
        if (conn.fragParts) {
          conn.fragParts.push(payload);
          if (fin) {
            const whole = new Uint8Array(
              conn.fragParts.reduce((n, p) => n + p.length, 0));
            let o = 0;
            for (const p of conn.fragParts) { whole.set(p, o); o += p.length; }
            xWsDeliver(conn, conn.fragOp, whole);
            conn.fragParts = null;
          }
        }
      } else if (opcode === 1 || opcode === 2) {
        if (fin) xWsDeliver(conn, opcode, payload);
        else { conn.fragOp = opcode; conn.fragParts = [payload]; }
      }
    }
  }

  async function xWsHandshake(conn, headBytes, rest) {
    const headText = textDecoder.decode(headBytes);
    const lines = headText.split('\r\n');
    const target = (lines[0].split(' ')[1]) || '/';
    let key = '', protocols = [];
    for (const line of lines.slice(1)) {
      const c = line.indexOf(':');
      if (c <= 0) continue;
      const name = line.slice(0, c).trim().toLowerCase();
      const value = line.slice(c + 1).trim();
      if (name === 'sec-websocket-key') key = value;
      if (name === 'sec-websocket-protocol') {
        protocols = value.split(',').map((s) => s.trim()).filter(Boolean);
      }
    }
    const scheme = conn.scheme || 'ws';
    let url = target;
    if (!/^[a-zA-Z][a-zA-Z0-9+.-]*:\/\//.test(url)) {
      url = `${scheme}://${xHttpAuthority(conn)}` +
        (url.startsWith('/') ? url : `/${url}`);
    }
    let opened = false;
    try {
      const ws = new WebSocket(url, protocols.length ? protocols : undefined);
      ws.binaryType = 'arraybuffer';
      conn.ws = ws;
      ws.onmessage = (ev) => {
        const item = typeof ev.data === 'string'
          ? { bytes: textEncoder.encode(ev.data), binary: false }
          : { bytes: new Uint8Array(ev.data), binary: true };
        if (conn.wsWaiter) {
          const waiter = conn.wsWaiter;
          conn.wsWaiter = null;
          waiter(item);
        } else conn.msgQueue.push(item);
      };
      ws.onclose = () => {
        conn.wsState = 3;
        if (conn.wsWaiter) {
          const waiter = conn.wsWaiter;
          conn.wsWaiter = null;
          waiter(null);
        }
      };
      ws.onerror = () => { /* onclose follows and settles state */ };
      await new Promise((resolve, reject) => {
        ws.onopen = () => resolve();
        const prevClose = ws.onclose;
        ws.onclose = (ev) => { prevClose(ev); reject(new Error('websocket closed during handshake')); };
        const prevError = ws.onerror;
        ws.onerror = (ev) => { prevError(ev); reject(new Error('websocket error during handshake')); };
      });
      // The close/error handlers installed for the open wait
      // stay in place; opening is complete.
      opened = true;
      conn.wsState = 2;
    } catch {
      conn.wsState = 3;
    }
    if (!opened) {
      conn.inQ.push(textEncoder.encode(
        'HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\n\r\n'));
      conn.hsDone = true;
      return;
    }
    const accept = xSha1Base64(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11');
    conn.inQ.push(textEncoder.encode(
      'HTTP/1.1 101 Switching Protocols\r\n' +
      'Upgrade: websocket\r\nConnection: Upgrade\r\n' +
      `Sec-WebSocket-Accept: ${accept}\r\n\r\n`));
    conn.hsDone = true;
    if (rest.length) {
      conn.frameChunks.push(rest);
      xWsFrames(conn);
    }
  }

  async function tinyc_xport_send(fd, bufPtr, len, flags) {
    const conn = xport.socks.get(fd);
    if (!conn) return xFail(X_EBADF);
    const bytes = readBytes(bufPtr, len);
    if (conn.kind === 'pair') {
      conn.pairOut.push(bytes);
      return len;
    }
    if (conn.kind === 'ws') {
      if (conn.wsState === 3 && conn.hsDone) return xFail(X_EPIPE);
      if (!conn.hsDone) {
        conn.hsChunks.push(bytes);
        conn.hsLen += bytes.length;
        const all = new Uint8Array(conn.hsLen);
        let w = 0;
        for (const c of conn.hsChunks) { all.set(c, w); w += c.length; }
        let idx = -1;
        for (let i = 0; i + 3 < all.length; i++) {
          if (all[i] === 13 && all[i + 1] === 10 && all[i + 2] === 13 && all[i + 3] === 10) { idx = i; break; }
        }
        if (idx < 0) return len;
        conn.hsChunks = [];
        conn.hsLen = 0;
        await xWsHandshake(conn, all.subarray(0, idx), all.slice(idx + 4));
        return len;
      }
      conn.frameChunks.push(bytes);
      xWsFrames(conn);
      return len;
    }
    // http
    if (conn.fetchState === 2 && conn.reqDone && conn.inQ.length === 0) {
      // A completed connection reused for the next request.
      conn.reqChunks = []; conn.reqLen = 0; conn.reqHeadLen = -1;
      conn.reqDone = false; conn.reqBody = null;
      conn.fetchState = 0; conn.fetchPromise = null;
    }
    conn.reqChunks.push(bytes);
    conn.reqLen += bytes.length;
    if (conn.reqHeadLen < 0) xHttpParseHead(conn);
    else {
      const all = new Uint8Array(conn.reqLen);
      let w = 0;
      for (const c of conn.reqChunks) { all.set(c, w); w += c.length; }
      xHttpMaybeDone(conn, all);
    }
    return len;
  }

  async function xWsNextMessage(conn) {
    for (;;) {
      if (conn.inQ.length > 0) return true;
      let item = conn.msgQueue.shift();
      if (!item) {
        if (conn.wsState === 3) return false;
        item = await new Promise((resolve) => { conn.wsWaiter = resolve; });
        if (!item) return conn.inQ.length > 0;
      }
      const payload = item.bytes;
      const head = [0x80 | (item.binary ? 2 : 1)];
      if (payload.length < 126) head.push(payload.length);
      else if (payload.length < 65536) {
        head.push(126, payload.length >> 8, payload.length & 255);
      } else {
        head.push(127);
        const lenBuf = new Uint8Array(8);
        let v = payload.length;
        for (let i = 7; i >= 0; i--) { lenBuf[i] = v & 255; v >>= 8; }
        conn.inQ.push(new Uint8Array([...head, ...lenBuf]));
        conn.inQ.push(payload);
        return true;
      }
      conn.inQ.push(new Uint8Array(head));
      conn.inQ.push(payload);
      return true;
    }
  }

  async function tinyc_xport_recv(fd, bufPtr, len, flags) {
    const conn = xport.socks.get(fd);
    if (!conn) return xFail(X_EBADF);
    if (conn.kind === 'pair') {
      if (conn.inQ.length > 0) {
        const out = conn.inQ.take(len);
        writeBytes(bufPtr, out);
        return out.length;
      }
      const peerClosed = conn.pairSide === 'a'
        ? conn.pairState.bClosed : conn.pairState.aClosed;
      if (peerClosed) return 0;
      return xFail(X_EAGAIN);
    }
    if (conn.kind === 'ws') {
      if (conn.inQ.length === 0 && conn.hsDone && conn.wsState === 2) {
        const got = await xWsNextMessage(conn);
        if (!got && conn.inQ.length === 0) return 0;
      }
      if (conn.inQ.length === 0) {
        if (conn.wsState === 3) return 0;
        return xFail(X_EAGAIN);
      }
      const out = conn.inQ.take(len);
      writeBytes(bufPtr, out);
      return out.length;
    }
    // http
    if (conn.inQ.length === 0) {
      if (!conn.reqDone) return xFail(X_EAGAIN);
      if (conn.fetchState === 0 || conn.fetchState === 1) {
        await xStartFetch(conn);
      }
      if (conn.fetchState === 3) return xFail(conn.fetchErr || X_ECONNREFUSED);
      if (conn.inQ.length === 0) return 0;
    }
    const out = conn.inQ.take(len);
    writeBytes(bufPtr, out);
    return out.length;
  }

  function xReadable(conn, wantRead) {
    if (conn.kind === 'pair') {
      const peerClosed = conn.pairSide === 'a'
        ? conn.pairState.bClosed : conn.pairState.aClosed;
      return conn.inQ.length > 0 || peerClosed;
    }
    if (conn.kind === 'ws') {
      return conn.inQ.length > 0 || conn.msgQueue.length > 0 ||
        (conn.wsState === 3 && conn.hsDone);
    }
    if (conn.inQ.length > 0) return true;
    if (!conn.reqDone) return false;
    if (conn.fetchState === 2 || conn.fetchState === 3) return true;
    return false;
  }

  function xWritable(conn) {
    if (conn.kind === 'ws' && conn.wsState === 3 && conn.hsDone) return false;
    return true;
  }

  const xSleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

  async function tinyc_xport_poll(fdsPtr, nfds, timeoutMs) {
    const deadline = timeoutMs < 0 ? Infinity : Date.now() + timeoutMs;
    for (;;) {
      let count = 0;
      const view = dv();
      for (let i = 0; i < nfds; i++) {
        const at = fdsPtr + i * 8;
        const fd = view.getInt32(at, true);
        const events = view.getInt16(at + 4, true);
        const conn = xport.socks.get(fd);
        let revents = 0;
        if (!conn) revents = 0x020;                       // POLLNVAL
        else {
          if ((events & 0x004) && xWritable(conn)) revents |= 0x004;
          if ((events & 0x005) !== 0 || events === 0) {
            if (conn.kind === 'http' && conn.reqDone &&
                conn.fetchState === 0 && (events & 0x001)) {
              // Asking for readability starts the fetch.
              await xStartFetch(conn);
            }
            if (xReadable(conn, true)) revents |= 0x001;
            if (conn.kind === 'http' && conn.fetchState === 3) revents |= 0x008;
            if (conn.kind === 'ws' && conn.wsState === 3 && conn.hsDone &&
                conn.inQ.length === 0 && conn.msgQueue.length === 0) {
              revents |= 0x010;                            // POLLHUP
            }
          }
        }
        view.setInt16(at + 6, revents, true);
        if (revents) count++;
      }
      if (count > 0) return count;
      const now = Date.now();
      if (now >= deadline) return 0;
      await xSleep(Math.min(25, Math.max(1, deadline - now)));
    }
  }

  async function tinyc_xport_select(nfds, readPtr, writePtr, exceptPtr, tvPtr) {
    let timeoutMs = -1;
    if (tvPtr) {
      const view = dv();
      timeoutMs = view.getInt32(tvPtr, true) * 1000 +
        Math.floor(view.getInt32(tvPtr + 4, true) / 1000);
    }
    const inSet = (ptr, fd) => {
      if (!ptr) return false;
      return (dv().getInt32(ptr + (fd >> 5) * 4, true) & (1 << (fd & 31))) !== 0;
    };
    const deadline = timeoutMs < 0 ? Infinity : Date.now() + timeoutMs;
    for (;;) {
      let count = 0;
      const readyR = [], readyW = [];
      for (let fd = 0; fd < nfds; fd++) {
        const conn = xport.socks.get(fd);
        if (!conn) continue;
        if (inSet(readPtr, fd) && xReadable(conn, true)) { readyR.push(fd); count++; }
        if (inSet(writePtr, fd) && xWritable(conn)) { readyW.push(fd); count++; }
      }
      if (count > 0 || Date.now() >= deadline) {
        const apply = (ptr, ready) => {
          if (!ptr) return;
          const words = Math.ceil(nfds / 32);
          for (let i = 0; i < words; i++) writeU32(ptr + i * 4, 0);
          for (const fd of ready) {
            const at = ptr + (fd >> 5) * 4;
            writeU32(at, readU32(at) | (1 << (fd & 31)));
          }
        };
        apply(readPtr, readyR);
        apply(writePtr, readyW);
        if (exceptPtr) {
          const words = Math.ceil(nfds / 32);
          for (let i = 0; i < words; i++) writeU32(exceptPtr + i * 4, 0);
        }
        return count;
      }
      await xSleep(Math.min(25, Math.max(1, deadline - Date.now())));
    }
  }

  function tinyc_xport_getsockopt(fd, level, optname, valPtr, lenPtr) {
    const conn = xport.socks.get(fd);
    if (!conn) return xFail(X_EBADF);
    if (valPtr) writeU32(valPtr, optname === 3 ? conn.type : 0);  // SO_TYPE
    if (lenPtr) writeU32(lenPtr, 4);
    return 0;
  }

  function tinyc_xport_setsockopt(fd, level, optname, valPtr, len) {
    const conn = xport.socks.get(fd);
    if (!conn) return xFail(X_EBADF);
    return 0;
  }

  function tinyc_xport_ioctl(fd, request, argPtr) {
    const conn = xport.socks.get(fd);
    if (!conn) return xFail(X_EBADF);
    return 0;
  }

  function xFillSockaddr(conn, ptr, lenPtr, peer) {
    const family = conn.family || AF_INET_X;
    let bytes, port = 0;
    if (family === AF_INET_X) {
      bytes = peer && conn.host ? (parseIPv4(conn.host) ??
        (() => { const k = [...xport.hosts.entries()].find(([, v]) => v === conn.host); return k ? parseIPv4(k[0]) : [127, 0, 0, 1]; })())
        : [127, 0, 0, 1];
      if (!bytes) bytes = [127, 0, 0, 1];
      if (peer) port = conn.port || 0;
    } else {
      bytes = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1];
      if (peer) port = conn.port || 0;
    }
    const len = xWriteSockaddr(ptr, family, port, bytes);
    if (lenPtr) writeU32(lenPtr, len);
    return 0;
  }

  function tinyc_xport_getsockname(fd, addrPtr, lenPtr) {
    const conn = xport.socks.get(fd);
    if (!conn) return xFail(X_EBADF);
    return xFillSockaddr(conn, addrPtr, lenPtr, false);
  }

  function tinyc_xport_getpeername(fd, addrPtr, lenPtr) {
    const conn = xport.socks.get(fd);
    if (!conn) return xFail(X_EBADF);
    return xFillSockaddr(conn, addrPtr, lenPtr, true);
  }

  function tinyc_xport_close(fd) {
    const conn = xport.socks.get(fd);
    if (!conn) return xFail(X_EBADF);
    xport.socks.delete(fd);
    if (conn.kind === 'pair' && conn.pairState) {
      if (conn.pairSide === 'a') conn.pairState.aClosed = true;
      else conn.pairState.bClosed = true;
    }
    if (conn.kind === 'ws' && conn.ws) {
      try { conn.ws.close(); } catch { /* already closed */ }
      conn.wsState = 3;
      if (conn.wsWaiter) {
        const waiter = conn.wsWaiter;
        conn.wsWaiter = null;
        waiter(null);
      }
    }
    return 0;
  }

  // ---------------------------------------------------------------
  // ucontext coroutines: the JS side of the bundled libtinycoro
  // (libs-config/coro/ucontext_wasm.c).  A context switch
  // suspends the running chain's whole wasm call stack with
  // JSPI and resumes another chain: the C stack lives in
  // linear memory, so a switch saves the stack pointer
  // (exchanged through the executing module's
  // __tinyc_dylink_swap_sp export, the same exchange the
  // runtime's thread machinery uses) and hands execution to
  // the target chain, whose own suspended call stack the
  // engine still holds.  The chain table and the context
  // states live here; the ucontext_t fields shared with the C
  // side are laid out in wasm-backend/include/ucontext.h.
  //
  // Every context denotes one execution chain.  getcontext
  // (tinyc_coro_bind) and a swapcontext outgoing context adopt
  // the running chain's identity; makecontext prepares a
  // fresh chain, which the first switch into it starts (the
  // entry trampoline is here: the function is called through
  // the process's indirect table under WebAssembly.promising,
  // and its return enters uc_link).  Two uses fail with a
  // named error, by design (see the header): switching to a
  // context of the chain that is already running, and
  // resuming a captured context after its chain has been
  // entered through another context (the stale capture: a
  // suspended call chain can be neither copied nor
  // re-entered).
  //
  // A chain that finishes with no uc_link to enter ends the
  // process, as does a guest exit() in any chain: the exit is
  // delivered as a poison value to parked chains in turn
  // (last parked, first woken), and each woken chain's C
  // wrapper answers it by calling exit with the pending code,
  // so the exit surfaces in the chain that owns the process
  // entry.  tinyc_coro_swap and tinyc_coro_switch are the
  // asynchronous pair: the import assemblies supply them
  // Suspending-wrapped where the execution path is
  // JSPI-wrapped, and as named-error stubs where it is not.
  // ---------------------------------------------------------------
  const CORO_OFF = {
    link: 0, state: 80, sp: 84, chain: 88, func: 92, argc: 96, args: 100,
  };
  const CORO_POISON = -2147483648;
  const coroChains = new Map();  // chain id -> { entryObj, wake, wakeRej, parkedSp, started }
  const coroUcps = new Map();    // ucontext address -> { chain, state }
  const coroParked = [];         // chain ids, in park order (stale ids possible)
  let coroCurrent = 0;
  let coroNextChain = 1;
  let coroExitCode = null;

  const coroReadI32 = (addr) => dv().getInt32(addr, true);
  const coroWriteI32 = (addr, v) => dv().setInt32(addr, v | 0, true);

  function coroExchangeSp(newSp) {
    const swap = holder?.instance?.exports?.__tinyc_dylink_swap_sp;
    if (typeof swap !== 'function') {
      throw new Error(
        'tinyc: ucontext: the running module does not export ' +
        '__tinyc_dylink_swap_sp; coroutine switching needs a ' +
        'tinyc-built module');
    }
    return swap(newSp | 0) | 0;
  }

  function coroMisuse(what) {
    throw new Error(
      `tinyc: ucontext: ${what} is not supported (a captured ` +
      'context is a live call chain: it cannot be copied or ' +
      're-entered; use makecontext with swapcontext)');
  }

  function coroMainChain() {
    if (coroCurrent === 0) {
      coroCurrent = coroNextChain++;
      coroChains.set(coroCurrent, {
        entryObj: 0, wake: null, wakeRej: null, parkedSp: 0, started: true,
      });
    }
    return coroCurrent;
  }

  // The function a fresh chain starts with, with its
  // arguments read out of the context.  Resolved before any
  // state changes, so a chain that cannot start fails the
  // switching call itself, not the switch.
  function coroStartFn(ucp) {
    const table = options.processTable ??
      holder?.instance?.exports?.__indirect_function_table;
    const idx = coroReadI32(ucp + CORO_OFF.func);
    const fn = table && typeof table.get === 'function'
      ? table.get(idx) : null;
    if (typeof fn !== 'function') {
      throw new Error(
        `tinyc: ucontext: cannot start the context's function ` +
        `(table index ${idx} does not hold a function)`);
    }
    const argc = coroReadI32(ucp + CORO_OFF.argc);
    const args = [];
    for (let i = 0; i < argc; i++) {
      args.push(coroReadI32(ucp + CORO_OFF.args + 4 * i));
    }
    return { fn, args };
  }

  // Resolve a switch target: { chain, rec, fresh, ucp, start }
  // for an armed context, or null after recording EINVAL.
  // The named misuse cases throw.
  function coroTarget(ucp) {
    if (!ucp) { setErrno(ERRNO.EINVAL); return null; }
    const memChain = coroReadI32(ucp + CORO_OFF.chain);
    if (memChain === 0) {
      // Unknown to the runtime: a makecontext-prepared context
      // (its C side armed the state) mints its chain here;
      // anything else is a context nobody prepared.
      if (coroReadI32(ucp + CORO_OFF.state) !== 1) {
        setErrno(ERRNO.EINVAL);
        return null;
      }
      const start = coroStartFn(ucp);
      const chain = coroNextChain++;
      const rec = {
        entryObj: 0, wake: null, wakeRej: null, parkedSp: 0, started: false,
      };
      coroUcps.set(ucp, { chain, state: 1 });
      coroChains.set(chain, rec);
      coroWriteI32(ucp + CORO_OFF.chain, chain);
      return { chain, rec, fresh: true, ucp, start };
    }
    const known = coroUcps.get(ucp);
    if (!known || known.chain !== memChain) {
      setErrno(ERRNO.EINVAL);
      return null;
    }
    if (known.state === 3) {
      coroMisuse('resuming a stale captured context');
    }
    if (known.state !== 1) { setErrno(ERRNO.EINVAL); return null; }
    coroMainChain();
    if (known.chain === coroCurrent) {
      coroMisuse(
        'switching to the context of the chain that is already running');
    }
    return { chain: known.chain, rec: coroChains.get(known.chain), fresh: false, ucp };
  }

  // Park the running chain and hand execution to the target.
  // captureAddr is the outgoing context to stamp (0 for
  // setcontext, whose departure is anonymous).  Returns the
  // promise the running chain's switch call awaits: it
  // resolves with 0 on an ordinary resume and with
  // CORO_POISON when the process is unwinding to an exit.
  function coroSwitchTo(target, captureAddr) {
    const from = coroCurrent;
    const fromRec = coroChains.get(from);
    // The object the departing chain was entered through goes
    // stale, unless the chain leaves through that very object
    // (an ordinary swapcontext out of the entry context).
    if (fromRec.entryObj && fromRec.entryObj !== captureAddr) {
      const eo = coroUcps.get(fromRec.entryObj);
      if (eo && eo.state === 1) {
        eo.state = 3;
        coroWriteI32(fromRec.entryObj + CORO_OFF.state, 3);
      }
    }
    if (captureAddr) {
      coroUcps.set(captureAddr, { chain: from, state: 1 });
      coroWriteI32(captureAddr + CORO_OFF.chain, from);
      coroWriteI32(captureAddr + CORO_OFF.state, 1);
    }
    const targetSp = target.fresh
      ? coroReadI32(target.ucp + CORO_OFF.sp)
      : target.rec.parkedSp;
    fromRec.parkedSp = coroExchangeSp(targetSp);
    if (captureAddr) {
      coroWriteI32(captureAddr + CORO_OFF.sp, fromRec.parkedSp);
    }
    coroCurrent = target.chain;
    target.rec.entryObj = target.ucp;
    const parked = new Promise((resolve, reject) => {
      fromRec.wake = resolve;
      fromRec.wakeRej = reject;
      coroParked.push(from);
    });
    if (target.fresh) {
      target.rec.started = true;
      coroStartChain(target);
    } else if (target.rec.wake) {
      const wake = target.rec.wake;
      target.rec.wake = null;
      target.rec.wakeRej = null;
      wake(0);
    }
    return parked;
  }

  function coroStartChain(target) {
    if (typeof WebAssembly.promising !== 'function') {
      coroChainError(target.chain, new Error(
        'tinyc: ucontext: starting a coroutine requires ' +
        'WebAssembly.promising (JSPI), which this engine does ' +
        'not provide'));
      return;
    }
    let promise;
    try {
      promise = WebAssembly.promising(target.start.fn)(...target.start.args);
    } catch (err) {
      coroChainError(target.chain, err);
      return;
    }
    promise.then(
      () => coroChainFinished(target.chain, target.ucp),
      (err) => coroChainError(target.chain, err));
  }

  // A started chain's function returned: enter its uc_link,
  // or end the process when there is none.
  function coroChainFinished(chain, ucp) {
    const known = coroUcps.get(ucp);
    if (known) known.state = 2;
    coroWriteI32(ucp + CORO_OFF.state, 2);
    coroChains.delete(chain);
    if (coroExitCode !== null) { coroUnwind(); return; }
    const link = coroReadI32(ucp + CORO_OFF.link);
    if (link) {
      let target = null;
      try { target = coroTarget(link); } catch { target = null; }
      if (target && target.chain !== chain) {
        // No capture and no parking: the finished chain runs
        // no further code.
        const targetSp = target.fresh
          ? coroReadI32(link + CORO_OFF.sp)
          : target.rec.parkedSp;
        coroExchangeSp(targetSp);
        coroCurrent = target.chain;
        target.rec.entryObj = link;
        if (target.fresh) {
          target.rec.started = true;
          coroStartChain(target);
        } else if (target.rec.wake) {
          const wake = target.rec.wake;
          target.rec.wake = null;
          target.rec.wakeRej = null;
          wake(0);
        }
        return;
      }
    }
    coroExitCode = 0;
    coroUnwind();
  }

  function coroChainError(chain, err) {
    coroChains.delete(chain);
    if (err instanceof ShimExit ||
        (err && err.name === 'WasiExit' &&
         typeof err.exitCode === 'number')) {
      // A guest exit in this chain: the process exits with
      // that code, wherever the entry chain is parked.
      if (coroExitCode === null) coroExitCode = err.exitCode | 0;
      coroUnwind();
      return;
    }
    // A trap or host error in a suspended chain has no
    // context of its own to resume into: deliver it to the
    // most recently parked chain, the one waiting on this
    // chain's execution, and failing that, rethrow.
    while (coroParked.length) {
      const id = coroParked.pop();
      const rec = coroChains.get(id);
      if (rec && rec.wakeRej) {
        const rej = rec.wakeRej;
        rec.wake = null;
        rec.wakeRej = null;
        rej(err);
        return;
      }
    }
    throw err;
  }

  // Deliver the pending exit to parked chains, last parked
  // first.  Each woken chain's C wrapper answers the poison
  // value by calling exit with the pending code, which ends
  // the process in the entry chain and re-enters this unwind
  // from a started chain's error path.
  function coroUnwind() {
    while (coroParked.length) {
      const id = coroParked.pop();
      if (id === coroCurrent) continue;
      const rec = coroChains.get(id);
      if (rec && rec.wake) {
        const wake = rec.wake;
        rec.wake = null;
        rec.wakeRej = null;
        coroCurrent = id;
        coroExchangeSp(rec.parkedSp);
        wake(CORO_POISON);
        return;
      }
    }
    // No parked chain can carry the exit: throw it here, into
    // the completion path or switch call that asked.
    throw new ShimExit(coroExitCode | 0);
  }

  function tinyc_coro_bind(ucp) {
    if (!ucp) { setErrno(ERRNO.EINVAL); return -1; }
    const chain = coroMainChain();
    coroUcps.set(ucp, { chain, state: 1 });
    coroWriteI32(ucp + CORO_OFF.chain, chain);
    coroWriteI32(ucp + CORO_OFF.state, 1);
    return 0;
  }

  function tinyc_coro_swap(oucp, ucp) {
    if (!oucp) { setErrno(ERRNO.EINVAL); return -1; }
    coroMainChain();
    const target = coroTarget(ucp);
    if (!target) return -1;
    return coroSwitchTo(target, oucp);
  }

  function tinyc_coro_switch(ucp) {
    coroMainChain();
    const target = coroTarget(ucp);
    if (!target) return -1;
    return coroSwitchTo(target, 0);
  }

  function tinyc_coro_exit_code() {
    return coroExitCode | 0;
  }

  const env = {
    // memory / string
    memcpy,
    memmove,
    memset,
    memcmp,
    strlen,
    strcpy,
    strncpy,
    strcat,
    strncat,
    strcmp,
    strncmp,
    strchr,
    strrchr,
    strstr,
    strdup,
    memchr,
    strspn,
    strcspn,
    strpbrk,
    strtok,
    strerror,
    strcoll,
    strxfrm,
    // allocation
    malloc,
    calloc,
    realloc,
    free,
    // stdio
    printf,
    fprintf,
    vprintf: printf,
    vfprintf: fprintf,
    sprintf,
    vsprintf: sprintf,
    snprintf,
    vsnprintf: snprintf,
    puts,
    putchar,
    fputs,
    putc,
    fputc: putc,
    fwrite,
    fread,
    fgetc,
    getc: fgetc,
    getchar: () => fgetc(0),
    ungetc,
    fflush,
    feof,
    ferror,
    clearerr,
    __assert_fail,
    setbuf,
    setvbuf,
    perror,
    __errno_location,
    __h_errno_location,
    hstrerror,
    herror,
    // transport (see the tinyc_xport_* block above)
    tinyc_xport_socket,
    tinyc_xport_socketpair,
    tinyc_xport_connect,
    tinyc_xport_hint,
    tinyc_xport_send,
    tinyc_xport_recv,
    tinyc_xport_close,
    tinyc_xport_poll,
    tinyc_xport_select,
    tinyc_xport_getaddrinfo,
    tinyc_xport_freeaddrinfo,
    tinyc_xport_gethostbyname,
    tinyc_xport_gai_strerror,
    tinyc_xport_getsockopt,
    tinyc_xport_setsockopt,
    tinyc_xport_ioctl,
    tinyc_xport_getsockname,
    tinyc_xport_getpeername,
    // coroutines (see the tinyc_coro_* block above)
    tinyc_coro_bind,
    tinyc_coro_swap,
    tinyc_coro_switch,
    tinyc_coro_exit_code,
    fgets,
    scanf,
    fscanf,
    sscanf,
    vscanf: scanf,
    vfscanf: fscanf,
    vsscanf: sscanf,
    // stdlib
    exit,
    abort,
    atexit,
    atoi,
    atol,
    atoll,
    atof,
    strtol,
    strtoul,
    strtoll,
    strtoull,
    strtod,
    strtof,
    abs,
    labs,
    llabs,
    div,
    ldiv,
    lldiv,
    // <inttypes.h> imax family: intmax_t is long long on this
    // target, so these are the ll* implementations under their
    // standard names (declarations land with the header pass).
    imaxabs: llabs,
    imaxdiv: lldiv,
    strtoimax: strtoll,
    strtoumax: strtoull,
    bsearch,
    qsort,
    rand,
    srand,
    getenv,
    system,
    // ctype
    isalpha,
    isdigit,
    isspace,
    isalnum,
    isupper,
    islower,
    ispunct,
    iscntrl,
    isxdigit,
    isblank,
    isprint,
    isgraph,
    tolower,
    toupper,
    // math — the full <math.h> surface (see the implementation
    // block above). The l forms are the double implementations:
    // long double is double in this target's ABI.
    sin: Math.sin, sinf: asF32(Math.sin), sinl: Math.sin,
    cos: Math.cos, cosf: asF32(Math.cos), cosl: Math.cos,
    tan: Math.tan, tanf: asF32(Math.tan), tanl: Math.tan,
    asin: Math.asin, asinf: asF32(Math.asin), asinl: Math.asin,
    acos: Math.acos, acosf: asF32(Math.acos), acosl: Math.acos,
    atan: Math.atan, atanf: asF32(Math.atan), atanl: Math.atan,
    atan2: Math.atan2, atan2f: asF32(Math.atan2), atan2l: Math.atan2,
    sinh: Math.sinh, sinhf: asF32(Math.sinh), sinhl: Math.sinh,
    cosh: Math.cosh, coshf: asF32(Math.cosh), coshl: Math.cosh,
    tanh: Math.tanh, tanhf: asF32(Math.tanh), tanhl: Math.tanh,
    asinh: Math.asinh, asinhf: asF32(Math.asinh), asinhl: Math.asinh,
    acosh: Math.acosh, acoshf: asF32(Math.acosh), acoshl: Math.acosh,
    atanh: Math.atanh, atanhf: asF32(Math.atanh), atanhl: Math.atanh,
    exp: Math.exp, expf: asF32(Math.exp), expl: Math.exp,
    exp2: exp2Impl, exp2f: asF32(exp2Impl), exp2l: exp2Impl,
    expm1: Math.expm1, expm1f: asF32(Math.expm1), expm1l: Math.expm1,
    frexp, frexpf, frexpl: frexp,
    ilogb: ilogbImpl, ilogbf: ilogbImpl, ilogbl: ilogbImpl,
    ldexp: scalbnImpl, ldexpf: asF32(scalbnImpl), ldexpl: scalbnImpl,
    log: Math.log, logf: asF32(Math.log), logl: Math.log,
    log10: Math.log10, log10f: asF32(Math.log10), log10l: Math.log10,
    log1p: Math.log1p, log1pf: asF32(Math.log1p), log1pl: Math.log1p,
    log2: Math.log2, log2f: asF32(Math.log2), log2l: Math.log2,
    logb: logbImpl, logbf: logbImpl, logbl: logbImpl,
    modf, modff, modfl: modf,
    scalbn: scalbnImpl, scalbnf: asF32(scalbnImpl), scalbnl: scalbnImpl,
    scalbln: scalbnImpl, scalblnf: asF32(scalbnImpl), scalblnl: scalbnImpl,
    cbrt: Math.cbrt, cbrtf: asF32(Math.cbrt), cbrtl: Math.cbrt,
    fabs: Math.abs, fabsf: asF32(Math.abs), fabsl: Math.abs,
    hypot: Math.hypot, hypotf: asF32(Math.hypot), hypotl: Math.hypot,
    pow: powImpl, powf: asF32(powImpl), powl: powImpl,
    sqrt: Math.sqrt, sqrtf: asF32(Math.sqrt), sqrtl: Math.sqrt,
    erf: erfImpl, erff: asF32(erfImpl), erfl: erfImpl,
    erfc: erfcImpl, erfcf: asF32(erfcImpl), erfcl: erfcImpl,
    lgamma: lgammaImpl, lgammaf: asF32(lgammaImpl), lgammal: lgammaImpl,
    tgamma: tgammaImpl, tgammaf: asF32(tgammaImpl), tgammal: tgammaImpl,
    ceil: Math.ceil, ceilf: asF32(Math.ceil), ceill: Math.ceil,
    floor: Math.floor, floorf: asF32(Math.floor), floorl: Math.floor,
    nearbyint: rintImpl, nearbyintf: asF32(rintImpl), nearbyintl: rintImpl,
    rint: rintImpl, rintf: asF32(rintImpl), rintl: rintImpl,
    lrint: (x) => toLongSat(rintImpl(x)),
    lrintf: (x) => toLongSat(rintImpl(x)),
    lrintl: (x) => toLongSat(rintImpl(x)),
    llrint: (x) => toLLongSat(rintImpl(x)),
    llrintf: (x) => toLLongSat(rintImpl(x)),
    llrintl: (x) => toLLongSat(rintImpl(x)),
    round: roundImpl, roundf: asF32(roundImpl), roundl: roundImpl,
    lround: (x) => toLongSat(roundImpl(x)),
    lroundf: (x) => toLongSat(roundImpl(x)),
    lroundl: (x) => toLongSat(roundImpl(x)),
    llround: (x) => toLLongSat(roundImpl(x)),
    llroundf: (x) => toLLongSat(roundImpl(x)),
    llroundl: (x) => toLLongSat(roundImpl(x)),
    trunc: Math.trunc, truncf: asF32(Math.trunc), truncl: Math.trunc,
    fmod: (a, b) => a % b, fmodf: asF32((a, b) => a % b), fmodl: (a, b) => a % b,
    remainder: remainderImpl, remainderf: asF32(remainderImpl), remainderl: remainderImpl,
    remquo: remquoImpl, remquof: remquofImpl, remquol: remquoImpl,
    copysign: copysignImpl, copysignf: copysignfImpl, copysignl: copysignImpl,
    nan: nanImpl, nanf: nanfImpl, nanl: nanImpl,
    nextafter: nextafterImpl, nextafterf: nextafterfImpl, nextafterl: nextafterImpl,
    nexttoward: nextafterImpl, nexttowardf: nextafterfImpl, nexttowardl: nextafterImpl,
    fdim: fdimImpl, fdimf: asF32(fdimImpl), fdiml: fdimImpl,
    fmax: fmaxImpl, fmaxf: asF32(fmaxImpl), fmaxl: fmaxImpl,
    fmin: fminImpl, fminf: asF32(fminImpl), fminl: fminImpl,
    fma: fmaImpl, fmaf: fmafImpl, fmal: fmaImpl,
    // time
    time: (tloc) => {
      const sec = Math.floor(Date.now() / 1000);
      if (tloc) writeU32(tloc, sec);
      return sec;
    },
    clock: () => Math.floor(performance.now() * 1000),
    difftime: (a, b) => a - b,
    // TIME_UTC is the host wall clock — the same frame the
    // pthread layer's CLOCK_REALTIME abstimes use.
    timespec_get: (ts, base) => {
      if (base !== 1) return 0;
      const ms = Date.now();
      writeU32(ts, Math.floor(ms / 1000));
      writeU32(ts + 4, (ms % 1000) * 1000000);
      return 1;
    },
  };

  // The composed file layer's entries (fopen and family,
  // stat, directory iteration) join the table over the core
  // entries they extend (feof, ferror, clearerr, fflush).
  if (fileShims) Object.assign(env, fileShims.env);

  const result = { env };
  Object.defineProperty(result, 'reserveStatic', {
    value: reserveStatic,
    enumerable: false,
  });
  // The asynchronous file-open variant (see fopenAsync in
  // runtime-shims-files.mjs), on the same non-enumerable side
  // channel as the other state the import assembly needs from
  // this set: it is not an import itself, it replaces one
  // where the execution path can suspend. Present only when
  // a file layer was composed into this set.
  Object.defineProperty(result, 'asyncFileVariants', {
    value: fileShims ? { fopen: fileShims.fopenAsync } : {},
    enumerable: false,
  });
  // The allocator state object in use — in a process, the
  // memory-resident view over the header words, so the loader
  // reads and writes the same state the shims allocate from.
  Object.defineProperty(result, 'allocatorState', {
    value: allocState,
    enumerable: false,
  });
  // The error-number state in use, in both of its shapes —
  // one state, one definition. Sibling shim sets wired
  // through options.errnoState share the { value, cell }
  // object itself: the pthread layer's semaphore functions
  // write its fields directly, and the guest's cell address
  // is read from it. The one caller that executes a set's
  // functions on another thread's behalf — the coordinator
  // running a worker's forwarded transport call (net-request
  // op 8) — transfers the recorded code through the get/set
  // pair on that same object, and the worker's set takes it
  // back through the pair, so the calling thread's errno is
  // the one the call recorded, exactly as if the call had
  // run locally. The pair closes over this set's setErrno,
  // the object's own writer.
  if (typeof errnoState.get !== 'function') {
    Object.defineProperties(errnoState, {
      get: { value: () => errnoState.value },
      set: { value: (code) => setErrno(code) },
    });
  }
  Object.defineProperty(result, 'errnoState', {
    value: errnoState,
    enumerable: false,
  });
  // The resolver error-number state rides the same rails: a
  // shared object across a process's sets, with the get/set
  // pair the coordinator's op-8 transfer uses (a forwarded
  // gethostbyname that fails on the coordinator records its
  // code there; the calling worker takes it back, as with
  // errno).
  if (typeof hErrnoState.get !== 'function') {
    Object.defineProperties(hErrnoState, {
      get: { value: () => hErrnoState.value },
      set: { value: (code) => setHErrno(code) },
    });
  }
  Object.defineProperty(result, 'hErrnoState', {
    value: hErrnoState,
    enumerable: false,
  });
  return result;
}
