/* Thread support for dylink processes (threads design): the
 * simulated tier's scheduler, the pthread implementation shared
 * by both tiers' shim sets, and — for the real tier — the
 * worker-side runtime and coordinator protocol helpers.
 *
 * The pthread implementation lives here, in the process layer,
 * as functions over guest addresses and thread ids (design
 * §4.5/§10): direct modules reach it through the env shims
 * built below, and a translated bundle's runtime reaches the
 * same functions through the process services.
 *
 * Simulated-tier execution model (§4): exactly one guest
 * thread runs at a time. A thread's stack is parked by JSPI —
 * its entry is invoked through WebAssembly.promising and a
 * blocking shim returns a promise (through WebAssembly.
 * Suspending) exactly when it blocks. The scheduler's pump
 * resolves a parked thread's promise only when the rotation
 * selects that thread: wake and selection are separate steps,
 * so a wake recorded by one thread never resumes another
 * thread inside the first thread's operation.
 */

import { createDefaultShims, ShimExit } from './runtime-shims.mjs';

// -- error codes (the values the pthread.h of this ABI fixes) --
export const EPERM = 1, ENOENT = 2, ESRCH = 3, EAGAIN = 11,
  EFAULT = 14, EBUSY = 16, EEXIST = 17, EINVAL = 22, ENOSPC = 28,
  EDEADLK = 35, ENAMETOOLONG = 36, ENOSYS = 38, EOVERFLOW = 75,
  ETIMEDOUT = 110;

// -- reserved header words (design §5.6) --
export const HDR_KEY_COUNTER = 524, HDR_TID_COUNTER = 528,
  HDR_SEM_REGISTRY = 532;

const PTHREAD_KEYS_MAX = 128;
const PTHREAD_DESTRUCTOR_ITERATIONS = 4;
const DESTRUCTOR_ITERATIONS = 4;
const SLICE_MS = 16;          // §4.1 rotation slice budget
const SPIN_BUDGET = 2048;     // §4.4 spin iterations before a yield

/** Thrown by the pthread_exit shim to unwind the calling
 *  thread's stack; the entry wrapper turns it into the
 *  thread's exit value. Distinct from the exit() path: a
 *  thread that pthread_exits runs its TLS destructors, a
 *  thread caught by exit() does not (§2.3). */
export class ThreadExitSignal extends Error {
  constructor(value) {
    super('tinyc: pthread_exit');
    this.name = 'ThreadExitSignal';
    this.value = value | 0;
  }
}

function jspiError(what) {
  return new Error(
    `tinyc: ${what}: the simulated thread tier needs to park a ` +
    `direct module's stack, which requires WebAssembly.promising ` +
    `(JSPI); this engine does not provide it`);
}

let nextLocalThreadKey = 1;

export class ThreadRecord {
  constructor(id) {
    this.id = id;
    this.state = 'runnable';   // runnable | running | blocked | exited
    this.detached = false;
    this.joined = false;       // a join has been claimed
    this.exitValue = 0;
    this.joiners = [];         // threads blocked joining this one
    this.waitInfo = null;      // what a blocked thread waits on
    this.parkResolve = null;   // resolves the shim's park promise
    this.wakeValue = undefined;
    this.timer = null;         // pending timed-wait timer handle
    this.stepSettle = null;    // resolves the pump's step await
    this.savedSp = new Map();  // record -> saved stack pointer
    this.keyValuesAddr = 0;    // this thread's pthread_key value array
    this.invoke = null;        // () -> promise of the entry outcome
    this.started = false;
    this.localKey = nextLocalThreadKey++;
  }
}

/** The simulated tier's scheduler (design §4). Owned by the
 *  process; drives thread steps and host operations from one
 *  pump loop for the process's whole life. */
export class Scheduler {
  constructor(proc) {
    this.proc = proc;
    this.threads = new Map();
    this.joinedIds = new Set();  // tombstones for §6.2's EINVAL
    this.runnable = [];
    this.hostOps = [];
    this.current = null;       // ThreadRecord | 'host' | null
    this.hostDriving = false;  // a host op runs on thread 1's context
    this.contextOwner = null;  // thread whose sp/TLS are installed
    this.mainThread = null;
    this.mutexQueues = new Map();  // mutex addr -> [ThreadRecord]
    this.condQueues = new Map();   // cond addr -> [ThreadRecord]
    this.onceQueues = new Map();   // once addr -> [ThreadRecord]
    this.semQueues = new Map();    // semaphore addr -> [ThreadRecord]
    this.rwReadQueues = new Map(); // rwlock addr -> [ThreadRecord] (read mode)
    this.rwWriteQueues = new Map(); // rwlock addr -> [ThreadRecord] (write mode)
    this.barrierQueues = new Map(); // barrier addr -> [ThreadRecord]
    this.keyDtors = new Array(PTHREAD_KEYS_MAX).fill(0);
    this.keyLive = new Array(PTHREAD_KEYS_MAX).fill(false);
    this.processEnd = null;    // {type:'exit'|'entry'|'all-exited'|'fault'|'deadlock', ...}
    this.drivingRun = false;
    this._completion = null;   // {promise, resolve} for the run driver
    this._pumpRunning = false;
    this._nudgeResolve = null;
    this._sliceStart = 0;
  }

  // -- registry ---------------------------------------------------

  createMainThread() {
    const t = new ThreadRecord(1);
    this.mainThread = t;
    this.threads.set(1, t);
    this.contextOwner = t;
    return t;
  }

  /** The thread whose identity the current context acts with:
   *  the running thread, or the main thread while a host
   *  operation drives its context. Primitives that do not need
   *  to block work from either; park() is the single gate that
   *  fails by name when a host context would have to block
   *  (§4.1: the host has no stack to park). */
  actingThread() {
    if (this.current instanceof ThreadRecord) return this.current;
    return this.mainThread;
  }

  // -- pump ---------------------------------------------------------

  /** Start the pump if it is not running. The pump is a
   *  process-lifetime async loop; it idles on a nudge promise
   *  when there is nothing to do. */
  kick() {
    if (this._pumpRunning) return;
    this._pumpRunning = true;
    this._sliceStart = performance.now();
    (async () => {
      try {
        await this._pumpLoop();
      } catch (err) {
        if (!this.processEnd) {
          this.processEnd = { type: 'fault', error: err };
        }
        this._settleRun();
      } finally {
        this._pumpRunning = false;
      }
    })();
  }

  _nudge() {
    const r = this._nudgeResolve;
    this._nudgeResolve = null;
    if (r) r();
  }

  _waitNudge() {
    return new Promise((res) => { this._nudgeResolve = res; });
  }

  async _pumpLoop() {
    for (;;) {
      if (this.processEnd) { this._settleRun(); return; }
      const op = this.hostOps.shift();
      if (op) { await this._runHostOp(op); continue; }
      const thread = this.runnable.shift();
      if (thread) {
        if (thread.state === 'runnable') {
          if (performance.now() - this._sliceStart > SLICE_MS) {
            // §4.1: the slice is exhausted while threads remain
            // runnable — return to the outer layer briefly so
            // the host event loop is not starved.
            await new Promise((r) => setTimeout(r, 0));
            this._sliceStart = performance.now();
          }
          await this._step(thread);
          continue;
        }
        continue;
      }
      // Standstill: nobody runnable, no host op pending.
      if (this.drivingRun) {
        const cls = this._classifyStandstill();
        if (cls === 'deadlock') {
          this.processEnd = { type: 'deadlock', error: this._deadlockError() };
          this._settleRun();
          return;
        }
        if (cls === 'all-exited') {
          this.processEnd = { type: 'all-exited' };
          this._settleRun();
          return;
        }
      }
      await this._waitNudge();
    }
  }

  /** One rotation step: install the thread's context, start or
   *  resume it, and wait until it parks, yields or settles. */
  async _step(thread) {
    this.current = thread;
    thread.state = 'running';
    this.proc._installThreadContext(thread);
    const stepPromise = new Promise((res) => { thread.stepSettle = res; });
    if (!thread.started) {
      thread.started = true;
      let p;
      try {
        p = thread.invoke();
      } catch (err) {
        p = Promise.reject(err);
      }
      Promise.resolve(p).then(
        (value) => this._entrySettled(thread, { ok: true, value }),
        (err) => this._entrySettled(thread, { ok: false, err }));
    } else {
      const res = thread.parkResolve;
      thread.parkResolve = null;
      const wake = thread.wakeValue;
      thread.wakeValue = undefined;
      if (res) res(wake);
    }
    await stepPromise;
    thread.stepSettle = null;
    this.current = null;
  }

  _settleStep(thread) {
    const s = thread.stepSettle;
    thread.stepSettle = null;
    if (s) s();
  }

  /** The entry invocation of a thread returned or threw. The
   *  outcome is classified here, once: exit() from any thread
   *  ends the process (rule 1), pthread_exit and plain returns
   *  are per-thread exits, the main thread's entry return ends
   *  the process (rule 2), anything else is a process fault. */
  _entrySettled(thread, outcome) {
    if (thread.state === 'exited') { this._settleStep(thread); return; }
    if (!outcome.ok) {
      const err = outcome.err;
      if (err instanceof ThreadExitSignal) {
        this._exitThread(thread, err.value);
      } else if (isProcessExit(err)) {
        if (!this.processEnd) {
          this.processEnd = { type: 'exit', code: err.exitCode | 0 };
        }
        thread.state = 'exited';
        this._settleRun();
      } else {
        if (!this.processEnd) {
          this.processEnd = {
            type: 'fault',
            error: err instanceof WebAssembly.RuntimeError
              ? new Error(`tinyc: thread ${thread.id} trapped: ${err.message}`)
              : err,
          };
        }
        thread.state = 'exited';
        this._settleRun();
      }
      this._settleStep(thread);
      return;
    }
    // The entry returned a value.
    if (thread === this.mainThread && thread.mainEntry) {
      if (!this.processEnd) {
        this.processEnd = { type: 'entry', result: outcome.value };
      }
      thread.state = 'exited';
      this._settleRun();
      this._settleStep(thread);
      return;
    }
    this._exitThread(thread, outcome.value | 0);
    this._settleStep(thread);
  }

  /** Per-thread exit processing (§6.6), in order: TLS key
   *  destructors on the thread's own context, exit value
   *  stored, joiners woken, detached records reaped. */
  _exitThread(thread, value) {
    this.proc._installThreadContext(thread);
    this.current = thread;
    try {
      this._runKeyDestructors(thread);
    } catch (err) {
      if (!this.processEnd) {
        this.processEnd = { type: 'fault', error: err };
      }
      this._settleRun();
    } finally {
      this.current = null;
    }
    thread.exitValue = value | 0;
    thread.state = 'exited';
    const joiners = thread.joiners.splice(0);
    for (const j of joiners) this.wake(j, 'joined');
    if (thread.detached) this._reapThread(thread);
    // Rule 3 bookkeeping: if every thread has now exited, the
    // pump's standstill classification ends the process.
    this._nudge();
  }

  _reapThread(thread) {
    this.threads.delete(thread.id);
    // Reaping returns the thread's regions to their size
    // classes (§3.1): per-module stacks and TLS areas, and
    // the key value array. The exit value has already been
    // taken by the joiner, or the thread was detached.
    const proc = this.proc;
    for (const record of proc._loadOrder) {
      const stack = record.stackRegions?.get(thread.id);
      if (stack !== undefined) {
        proc._regionFree(stack, record.meta.stackSize, 16);
        record.stackRegions.delete(thread.id);
      }
      const tls = record.tlsAreas?.get(thread.id);
      if (tls !== undefined) {
        proc._regionFree(tls, record.meta.tlsSize,
          record.meta.tlsAlign || 4);
        record.tlsAreas.delete(thread.id);
      }
    }
    if (thread.keyValuesAddr) {
      proc._regionFree(thread.keyValuesAddr, PTHREAD_KEYS_MAX * 4, 4);
      thread.keyValuesAddr = 0;
    }
  }

  _runKeyDestructors(thread) {
    const proc = this.proc;
    if (!thread.keyValuesAddr) return;
    for (let pass = 0; pass < DESTRUCTOR_ITERATIONS; pass++) {
      let called = false;
      for (let key = 0; key < PTHREAD_KEYS_MAX; key++) {
        const dtor = this.keyDtors[key];
        if (!dtor) continue;
        const value = proc._readI32(thread.keyValuesAddr + key * 4);
        if (value === 0) continue;
        proc._writeI32(thread.keyValuesAddr + key * 4, 0);
        called = true;
        const fn = proc.table.get(dtor);
        if (typeof fn === 'function') fn(value);
      }
      if (!called) break;
    }
  }

  // -- parking and waking ------------------------------------------

  /** Park the calling thread on a wait the caller has already
   *  queued it for. Returns the promise the blocking shim hands
   *  to the engine; it resolves with the wake value when the
   *  rotation selects the thread again. */
  park(thread, waitInfo) {
    if (this.hostDriving || !(thread instanceof ThreadRecord)) {
      throw new Error(
        'tinyc: a blocking primitive was reached from the host ' +
        'context, which has no stack to park (threads design §4.1)');
    }
    if (!this.proc._jspi) throw jspiError('blocking primitive');
    thread.state = 'blocked';
    thread.waitInfo = waitInfo;
    thread.parkToken = (thread.parkToken ?? 0) + 1;
    const p = new Promise((res) => { thread.parkResolve = res; });
    this._settleStep(thread);
    return p;
  }

  /** Park with a deadline: whichever of wake and timeout comes
   *  first resumes the thread; the wake value says which. The
   *  deadline survives queue transfers (a cond waiter moved to
   *  its mutex's queue keeps the same park token). */
  parkTimed(thread, waitInfo, deadlineMs) {
    const p = this.park(thread, waitInfo);
    const token = thread.parkToken;
    const delay = Math.max(0, deadlineMs - Date.now());
    thread.timer = setTimeout(() => {
      thread.timer = null;
      if (thread.state === 'blocked' && thread.parkToken === token) {
        this._withdraw(thread);
        this.wake(thread, 'timeout');
      }
    }, delay);
    return p;
  }

  /** Park on a host resource (a retrieval). The resource's
   *  completion wakes the thread; the pump counts the wait as
   *  outstanding, never as deadlock. */
  parkOnHost(thread, startResource) {
    const p = this.park(thread, { kind: 'host' });
    let resource;
    try {
      resource = startResource();
    } catch (err) {
      resource = Promise.reject(err);
    }
    Promise.resolve(resource).then(
      () => this.wake(thread, 'host'),
      () => this.wake(thread, 'host'));
    return p;
  }

  /** Record a wake: the thread becomes runnable; the pump
   *  resumes it when the rotation reaches it. Never resumes
   *  inline (§4.1). */
  wake(thread, value) {
    if (thread.state !== 'blocked') return;
    if (thread.timer) { clearTimeout(thread.timer); thread.timer = null; }
    thread.state = 'runnable';
    thread.waitInfo = null;
    thread.wakeValue = value;
    this.runnable.push(thread);
    this._nudge();
  }

  /** A yield: the step ends and the thread re-queues at the
   *  tail (§4.4). The returned promise resolves when the
   *  rotation selects the thread again. */
  yieldThread(thread) {
    if (this.hostDriving || !(thread instanceof ThreadRecord)) {
      throw new Error(
        'tinyc: a yield was reached from the host context, which ' +
        'has no stack to park (threads design §4.1)');
    }
    if (!this.proc._jspi) throw jspiError('sched_yield');
    thread.state = 'runnable';
    this.runnable.push(thread);
    const p = new Promise((res) => { thread.parkResolve = res; });
    this._settleStep(thread);
    this._nudge();
    return p;
  }

  /** Remove a blocked thread from whatever queue holds it
   *  (timeout withdrawal, §6.3). Queue entries are cleaned
   *  lazily elsewhere; here the waitInfo identity is what
   *  matters. */
  _withdraw(thread) {
    const info = thread.waitInfo;
    if (!info) return;
    const queue = info.kind === 'mutex' ? this.mutexQueues.get(info.addr)
      : info.kind === 'cond' ? this.condQueues.get(info.addr)
      : info.kind === 'once' ? this.onceQueues.get(info.addr)
      : info.kind === 'sem' ? this.semQueues.get(info.addr)
      : info.kind === 'barrier' ? this.barrierQueues.get(info.addr)
      : null;
    if (queue) {
      const i = queue.indexOf(thread);
      if (i >= 0) queue.splice(i, 1);
    }
    if (info.kind === 'rwlock') {
      // A read-write lock wait sits in one of two queues by
      // mode; withdraw from whichever holds the thread.
      for (const map of [this.rwReadQueues, this.rwWriteQueues]) {
        const q = map.get(info.addr);
        if (!q) continue;
        const i = q.indexOf(thread);
        if (i >= 0) q.splice(i, 1);
      }
    }
    if (info.kind === 'join' && info.target) {
      const i = info.target.joiners.indexOf(thread);
      if (i >= 0) info.target.joiners.splice(i, 1);
    }
  }

  enqueue(queueMap, addr, thread) {
    let q = queueMap.get(addr);
    if (!q) { q = []; queueMap.set(addr, q); }
    q.push(thread);
  }

  dequeue(queueMap, addr) {
    const q = queueMap.get(addr);
    if (!q) return null;
    while (q.length > 0) {
      const t = q.shift();
      if (t.state === 'blocked' && t.waitInfo) return t;
    }
    return null;
  }

  // -- host operations (§4.1) ---------------------------------------

  /** Run a host operation that executes guest code through the
   *  rotation, on the main thread's context. Returns a promise
   *  for the operation's result. */
  enqueueHostOp(fn) {
    return new Promise((resolve, reject) => {
      if (this.processEnd) {
        reject(new Error('tinyc: the process has ended'));
        return;
      }
      this.hostOps.push({ fn, resolve, reject });
      this.kick();
      this._nudge();
    });
  }

  async _runHostOp(op) {
    const main = this.mainThread;
    this.current = main;
    this.hostDriving = true;
    this.proc._installThreadContext(main);
    try {
      const value = await op.fn();
      op.resolve(value);
    } catch (err) {
      if (isProcessExit(err) && !this.processEnd) {
        this.processEnd = { type: 'exit', code: err.exitCode | 0 };
        this._settleRun();
      }
      op.reject(err);
    } finally {
      this.hostDriving = false;
      this.current = null;
    }
  }

  // -- run driving ----------------------------------------------------

  /** The promise a threaded runMainModule awaits: resolves
   *  with the processEnd record. */
  runCompletion() {
    if (!this._completion) {
      let resolve;
      const promise = new Promise((res) => { resolve = res; });
      this._completion = { promise, resolve };
    }
    return this._completion.promise;
  }

  _settleRun() {
    if (this._completion && this.processEnd) {
      const c = this._completion;
      this._completion = null;
      c.resolve(this.processEnd);
    }
    // Host operations still queued at process end fail by name.
    if (this.processEnd) {
      for (const op of this.hostOps.splice(0)) {
        op.reject(new Error('tinyc: the process has ended'));
      }
    }
    this._nudge();
  }

  // -- standstill classification (§4.6) -------------------------------

  _classifyStandstill() {
    let live = 0;
    let syncBlocked = 0;
    for (const t of this.threads.values()) {
      if (t.state === 'exited') continue;
      live++;
      if (t.state === 'blocked') {
        const kind = t.waitInfo?.kind;
        if (kind === 'host' || t.timer) return 'waiting';
        syncBlocked++;
      }
    }
    if (live === 0) return 'all-exited';
    if (syncBlocked === live) return 'deadlock';
    return 'waiting';
  }

  _deadlockError() {
    const parts = [];
    for (const t of this.threads.values()) {
      if (t.state !== 'blocked' || !t.waitInfo) continue;
      const info = t.waitInfo;
      if (info.kind === 'mutex') {
        const owner = this.proc._readI32(info.addr + 4);
        parts.push(
          `thread ${t.id} waits on the mutex at 0x${info.addr.toString(16)} ` +
          `(owner: thread ${owner})`);
      } else if (info.kind === 'cond') {
        parts.push(
          `thread ${t.id} waits on the condition variable at ` +
          `0x${info.addr.toString(16)}`);
      } else if (info.kind === 'join') {
        parts.push(`thread ${t.id} waits to join thread ${info.target.id}`);
      } else if (info.kind === 'once') {
        parts.push(
          `thread ${t.id} waits on the pthread_once control at ` +
          `0x${info.addr.toString(16)}`);
      } else if (info.kind === 'sem') {
        parts.push(
          `thread ${t.id} waits on the semaphore at ` +
          `0x${info.addr.toString(16)}`);
      } else if (info.kind === 'rwlock') {
        parts.push(
          `thread ${t.id} waits for the read-write lock at ` +
          `0x${info.addr.toString(16)}`);
      } else if (info.kind === 'barrier') {
        parts.push(
          `thread ${t.id} waits at the barrier at ` +
          `0x${info.addr.toString(16)}`);
      } else {
        parts.push(`thread ${t.id} waits (${info.kind})`);
      }
    }
    return new Error(
      `tinyc: deadlock: no thread can run and nothing is ` +
      `outstanding: ${parts.join('; ')}`);
  }
}

function isProcessExit(err) {
  return err && (err.name === 'ShimExit' || err.name === 'WasiExit') &&
    typeof err.exitCode === 'number';
}

// ---------------------------------------------------------------------
// The pthread implementation (design §6), as process-layer
// functions over a context { proc, scheduler } — the simulated
// tier's realization of every wait is the scheduler; the object
// words live in guest memory in both tiers.
// ---------------------------------------------------------------------

const MUTEX_STATE = 0, MUTEX_OWNER = 4, MUTEX_COUNT = 8, MUTEX_KIND = 12;
const COND_SEQ = 0, COND_WAITERS = 4, COND_CLOCK = 8;

function mutexAttempt(ctx, thread, m) {
  const proc = ctx.proc;
  const kind = proc._readI32(m + MUTEX_KIND);
  if (kind === -1) return { code: EINVAL };
  const state = proc._readI32(m + MUTEX_STATE);
  if (state === 0) {
    proc._writeI32(m + MUTEX_STATE, 1);
    proc._writeI32(m + MUTEX_OWNER, thread.id);
    proc._writeI32(m + MUTEX_COUNT, 1);
    return { code: 0 };
  }
  if (proc._readI32(m + MUTEX_OWNER) === thread.id) {
    if (kind === 2) {
      const count = proc._readI32(m + MUTEX_COUNT);
      if (count >= 0x7fffffff) return { code: EDEADLK };
      proc._writeI32(m + MUTEX_COUNT, count + 1);
      return { code: 0 };
    }
    if (kind === 1) return { code: EDEADLK };
    // A normal mutex relocked by its owner deadlocks against
    // itself; the wait below simply never wakes, and the
    // simulated tier's deadlock detector names it (§6.3).
    return { block: true };
  }
  proc._writeI32(m + MUTEX_STATE, 2);
  return { block: true };
}

/** Release a held mutex without the wake; returns an error
 *  code or 0. Used by unlock and by cond wait's release step. */
function mutexRelease(ctx, thread, m) {
  const proc = ctx.proc;
  const kind = proc._readI32(m + MUTEX_KIND);
  if (kind === -1) return EINVAL;
  if (proc._readI32(m + MUTEX_STATE) === 0) return EINVAL;
  if (proc._readI32(m + MUTEX_OWNER) !== thread.id) return EPERM;
  if (kind === 2) {
    const count = proc._readI32(m + MUTEX_COUNT) - 1;
    proc._writeI32(m + MUTEX_COUNT, count);
    if (count > 0) return 0;
  }
  proc._writeI32(m + MUTEX_STATE, 0);
  proc._writeI32(m + MUTEX_OWNER, 0);
  proc._writeI32(m + MUTEX_COUNT, 0);
  return 0;
}

function mutexWakeOne(ctx, m) {
  const sched = ctx.scheduler;
  const waiter = sched.dequeue(sched.mutexQueues, m);
  if (waiter) sched.wake(waiter, 'mutex');
}

function abstimeToDateMs(proc, abstimePtr) {
  const sec = proc._readI32(abstimePtr);
  const nsec = proc._readI32(abstimePtr + 4);
  return sec * 1000 + Math.floor(nsec / 1e6);
}

// -- scheduling (<sched.h>, design §6.10) --
// One process, one scheduling domain: the policy is
// SCHED_OTHER and the priority 0, and the answers below are
// those facts stated through the native API's outcomes,
// measured against an ordinary native process. The calls
// never block, so both tiers share this one body over their
// own memory and errno access:
//   fail(code)   record the code in the guest errno (the
//                -1/errno discipline the semaphore API also
//                uses) and return -1
//   readI32 / writeI32   the guest's words
//   bytes()      a Uint8Array over the process memory, for
//                the affinity mask's byte-exact fill
// The pid discipline is the native one: 0 is the process
// itself, a positive pid names a process that does not exist
// here (ESRCH), a negative one is EINVAL.
const SCHED_OTHER = 0, SCHED_FIFO = 1, SCHED_RR = 2,
  SCHED_BATCH = 3, SCHED_IDLE = 5, SCHED_DEADLINE = 6;

function schedPolicyValid(policy) {
  return policy === SCHED_OTHER || policy === SCHED_FIFO ||
    policy === SCHED_RR || policy === SCHED_BATCH ||
    policy === SCHED_IDLE || policy === SCHED_DEADLINE;
}

const CPU_SETSIZE = 1024;

/** The processors the process may run on: every logical
 *  processor the host reports — at least one, at most the
 *  set's CPU_SETSIZE. */
function schedCpuCount() {
  const n = Math.floor(globalThis.navigator?.hardwareConcurrency ?? 0);
  return n >= 1 ? Math.min(n, CPU_SETSIZE) : 1;
}

function createSchedShims(io) {
  const fail = io.fail;
  function checkPid(pid) {
    if (pid < 0) return EINVAL;
    if (pid > 0) return ESRCH;
    return 0;
  }
  return {
    sched_get_priority_max(policy) {
      if (!schedPolicyValid(policy)) return fail(EINVAL);
      return policy === SCHED_FIFO || policy === SCHED_RR ? 99 : 0;
    },
    sched_get_priority_min(policy) {
      if (!schedPolicyValid(policy)) return fail(EINVAL);
      return policy === SCHED_FIFO || policy === SCHED_RR ? 1 : 0;
    },
    sched_getscheduler(pid) {
      const bad = checkPid(pid);
      if (bad) return fail(bad);
      return SCHED_OTHER;
    },
    sched_setscheduler(pid, policy, paramPtr) {
      const bad = checkPid(pid);
      if (bad) return fail(bad);
      if (!paramPtr) return fail(EFAULT);
      if (!schedPolicyValid(policy)) return fail(EINVAL);
      if (policy === SCHED_FIFO || policy === SCHED_RR) {
        // A real-time policy is exactly what an ordinary
        // process may not grant itself on a native system.
        return fail(EPERM);
      }
      if (policy !== SCHED_OTHER) {
        // The scheduler has the one class; the remaining
        // native policies are not values it can take.
        return fail(EINVAL);
      }
      // SCHED_OTHER's one priority is 0, as sched_setparam
      // rules it below.
      if (io.readI32(paramPtr) !== 0) return fail(EINVAL);
      return 0;
    },
    sched_getparam(pid, paramPtr) {
      const bad = checkPid(pid);
      if (bad) return fail(bad);
      if (!paramPtr) return fail(EFAULT);
      io.writeI32(paramPtr, 0);
      return 0;
    },
    sched_setparam(pid, paramPtr) {
      const bad = checkPid(pid);
      if (bad) return fail(bad);
      if (!paramPtr) return fail(EFAULT);
      if (io.readI32(paramPtr) !== 0) return fail(EINVAL);
      return 0;
    },
    sched_rr_get_interval(pid, intervalPtr) {
      const bad = checkPid(pid);
      if (bad) return fail(bad);
      if (!intervalPtr) return fail(EFAULT);
      // Neither tier has a round-robin quantum; the interval
      // of the one policy is zero, the value the win32
      // target's implementation also reports.
      io.writeI32(intervalPtr, 0);
      io.writeI32(intervalPtr + 4, 0);
      return 0;
    },
    sched_getaffinity(pid, cpusetsize, setPtr) {
      const bad = checkPid(pid);
      if (bad) return fail(bad);
      if (!setPtr) return fail(EFAULT);
      const count = schedCpuCount();
      if (cpusetsize < Math.ceil(count / 8)) return fail(EINVAL);
      const bytes = io.bytes();
      bytes.fill(0, setPtr, setPtr + cpusetsize);
      for (let cpu = 0; cpu < count; cpu++) {
        bytes[setPtr + (cpu >> 3)] |= 1 << (cpu & 7);
      }
      return 0;
    },
    sched_setaffinity(pid, cpusetsize, setPtr) {
      const bad = checkPid(pid);
      if (bad) return fail(bad);
      if (!setPtr) return fail(EFAULT);
      if (cpusetsize === 0) return fail(EINVAL);
      // The native call fails EINVAL when the mask names no
      // processor the process may run on; that much is
      // decidable here and is decided the same way.
      const count = schedCpuCount();
      const bytes = io.bytes();
      const span = Math.min(cpusetsize, Math.ceil(count / 8));
      let any = false;
      for (let i = 0; i < span && !any; i++) {
        let bits = bytes[setPtr + i];
        if (i === (count >> 3) && count % 8 !== 0) {
          bits &= (1 << (count % 8)) - 1;
        }
        any = bits !== 0;
      }
      if (!any) return fail(EINVAL);
      // A mask that does name runnable processors still
      // cannot be applied: no part of either tier can pin a
      // thread to a processor (§6.10).
      return fail(ENOSYS);
    },
  };
}

/** Build the pthread env shim set for the simulated tier.
 *  Blocking shims return a promise exactly when they block;
 *  index.mjs wraps the blocking subset in WebAssembly.
 *  Suspending for the process's modules. */
export function createSimPthreadShims(proc, scheduler) {
  const ctx = { proc, scheduler };
  const cur = () => scheduler.actingThread();
  // A thread's key value array (§7.1), allocated on first use:
  // before the main module loads, the allocator frontier is
  // still inside the span its data image lands on.
  const keyArray = (thread) => {
    if (!thread.keyValuesAddr) {
      thread.keyValuesAddr = proc._reserveStatic(PTHREAD_KEYS_MAX * 4, 4);
    }
    return thread.keyValuesAddr;
  };

  function mutexLockLoop(thread, m, deadlineMs) {
    const attempt = mutexAttempt(ctx, thread, m);
    if (!attempt.block) return attempt.code;
    scheduler.enqueue(scheduler.mutexQueues, m, thread);
    const info = { kind: 'mutex', addr: m };
    const parked = deadlineMs === null
      ? scheduler.park(thread, info)
      : scheduler.parkTimed(thread, info, deadlineMs);
    return parked.then((wake) => {
      if (wake === 'timeout') return ETIMEDOUT;
      return mutexLockLoop(thread, m, deadlineMs);
    });
  }

  function condWaitImpl(thread, c, m, deadlineMs) {
    // §6.4, in order: record seq, count the waiter, release
    // the mutex (a recursive mutex is fully released and its
    // count restored on re-acquire), wait, re-acquire.
    const savedCount = proc._readI32(m + MUTEX_KIND) === 2
      ? proc._readI32(m + MUTEX_COUNT) : 1;
    proc._writeI32(c + COND_WAITERS, proc._readI32(c + COND_WAITERS) + 1);
    proc._writeI32(m + MUTEX_STATE, 0);
    proc._writeI32(m + MUTEX_OWNER, 0);
    proc._writeI32(m + MUTEX_COUNT, 0);
    mutexWakeOne(ctx, m);
    scheduler.enqueue(scheduler.condQueues, c, thread);
    const info = { kind: 'cond', addr: c, mutex: m };
    const parked = deadlineMs === null
      ? scheduler.park(thread, info)
      : scheduler.parkTimed(thread, info, deadlineMs);
    return parked.then((wake) => {
      proc._writeI32(c + COND_WAITERS, proc._readI32(c + COND_WAITERS) - 1);
      const code = mutexLockLoop(thread, m, null);
      const restore = () => {
        if (proc._readI32(m + MUTEX_KIND) === 2) {
          proc._writeI32(m + MUTEX_COUNT, savedCount);
        }
        return wake === 'timeout' ? ETIMEDOUT : 0;
      };
      if (code && typeof code.then === 'function') return code.then(restore);
      return restore();
    });
  }

  // -- semaphores, read-write locks, barriers (§6.7-§6.9) --
  // Object layouts are the shipped headers' own; the offsets
  // here mirror them word for word.
  const SEM_VALUE = 0, SEM_WAITERS = 4, SEM_PSHARED = 8, SEM_STATE = 12;
  const SEM_VALUE_MAX = 2147483647;
  const RW_STATE = 0, RW_WRITER = 4, RW_WAITERS = 8, RW_KIND = 12;
  const BAR_COUNT = 0, BAR_SEQ = 4, BAR_WAITERS = 8, BAR_STATE = 12;

  // The semaphore API's error discipline is its own, not the
  // pthread return-code one: a failing call returns -1 and
  // records the code in the guest's errno cell, the one the
  // process's default shim set owns. The state object is
  // shared with that set at construction (index.mjs wires
  // proc._errnoState into both), so a sem failure is visible
  // through <errno.h>'s errno exactly like a libc failure.
  function semFail(code) {
    const st = proc._errnoState;
    if (st) {
      st.value = code;
      if (st.cell) proc._writeI32(st.cell, code);
    }
    return -1;
  }

  // The scheduling surface (§6.10) shares the semaphore
  // API's -1/errno discipline, so it records through the
  // same helper.
  const schedShims = createSchedShims({
    fail: semFail,
    readI32: (addr) => proc._readI32(addr),
    writeI32: (addr, v) => proc._writeI32(addr, v),
    bytes: () => new Uint8Array(proc.memory.buffer),
  });

  /** The sem_wait loop: take a unit if one is posted,
   *  otherwise queue until a post wakes this thread or the
   *  deadline passes. The waiters word counts the threads
   *  inside the wait (sem_destroy's EBUSY reads it), balanced
   *  around the park like the cond waiters word. */
  async function semWaitLoop(thread, s, deadlineMs) {
    for (;;) {
      if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
      if (proc._readI32(s + SEM_VALUE) > 0) {
        proc._writeI32(s + SEM_VALUE, proc._readI32(s + SEM_VALUE) - 1);
        return 0;
      }
      proc._writeI32(s + SEM_WAITERS, proc._readI32(s + SEM_WAITERS) + 1);
      scheduler.enqueue(scheduler.semQueues, s, thread);
      const info = { kind: 'sem', addr: s };
      const outcome = deadlineMs === null
        ? await scheduler.park(thread, info)
        : await scheduler.parkTimed(thread, info, deadlineMs);
      proc._writeI32(s + SEM_WAITERS, proc._readI32(s + SEM_WAITERS) - 1);
      if (outcome === 'timeout') return semFail(ETIMEDOUT);
    }
  }

  /** One acquisition attempt on a read-write lock. Returns 0
   *  when the lock is taken, null when the caller must block,
   *  or an error code. The state word's sign is the mode:
   *  readers share a positive count, a writer is -1 with the
   *  writer word naming it. */
  function rwTryAcquire(thread, rw, write) {
    if (proc._readI32(rw + RW_KIND) === -1) return EINVAL;
    const state = proc._readI32(rw + RW_STATE);
    if (write) {
      // Recursive write acquisition is a deadlock the caller
      // can see coming; naming it beats parking forever.
      if (state === -1 && proc._readI32(rw + RW_WRITER) === thread.id) {
        return EDEADLK;
      }
      if (state !== 0) return null;
      proc._writeI32(rw + RW_STATE, -1);
      proc._writeI32(rw + RW_WRITER, thread.id);
      return 0;
    }
    if (state === -1) {
      // A reader arriving while it holds the write lock is
      // the one legitimate re-entry; the read hold folds into
      // the write hold and the matching unlock is the write
      // one.
      if (proc._readI32(rw + RW_WRITER) === thread.id) return 0;
      return null;
    }
    proc._writeI32(rw + RW_STATE, state + 1);
    return 0;
  }

  /** Release policy, run whenever a hold fully releases: a
   *  waiting writer goes first (a steady reader stream must
   *  not starve it), otherwise every waiting reader goes —
   *  they share the lock, so waking one would only make the
   *  rest wait for a release that is not coming. */
  function rwWakeNext(rw) {
    const writer = scheduler.dequeue(scheduler.rwWriteQueues, rw);
    if (writer) {
      scheduler.wake(writer, 'rwlock');
      return;
    }
    for (;;) {
      const reader = scheduler.dequeue(scheduler.rwReadQueues, rw);
      if (!reader) return;
      scheduler.wake(reader, 'rwlock');
    }
  }

  async function rwLockLoop(thread, rw, write, deadlineMs) {
    for (;;) {
      const got = rwTryAcquire(thread, rw, write);
      if (got !== null) return got;
      proc._writeI32(rw + RW_WAITERS, proc._readI32(rw + RW_WAITERS) + 1);
      scheduler.enqueue(
        write ? scheduler.rwWriteQueues : scheduler.rwReadQueues, rw, thread);
      const info = { kind: 'rwlock', addr: rw };
      const outcome = deadlineMs === null
        ? await scheduler.park(thread, info)
        : await scheduler.parkTimed(thread, info, deadlineMs);
      proc._writeI32(rw + RW_WAITERS, proc._readI32(rw + RW_WAITERS) - 1);
      if (outcome === 'timeout') return ETIMEDOUT;
    }
  }

  // -- the named-semaphore registry (§6.7) --
  // A process-wide table in the process's own memory, created
  // on first use; its address lives in the reserved header
  // word HDR_SEM_REGISTRY. Entry layout (bytes): state +0
  // (0 empty, 1 live), refs +4, unlinked +8, nameLen +12,
  // the sem_t itself at +16, the name bytes at +32 (at most
  // SEM_NAME_BYTES - 1 characters and a NUL). Registry
  // operations never block, and in this tier a shim call runs
  // to completion with no other guest thread interleaved, so
  // the table needs no lock here; the real tier guards the
  // same layout with the spin word at the table's head.
  const SEM_REG_ENTRY = 96, SEM_REG_MAX = 32, SEM_NAME_BYTES = 64;
  const REG_STATE = 0, REG_REFS = 4, REG_UNLINKED = 8,
    REG_NAMELEN = 12, REG_SEM = 16, REG_NAME = 32;

  function semRegistry(create) {
    let reg = proc._readI32(HDR_SEM_REGISTRY);
    if (!reg && create) {
      reg = proc._reserveStatic(SEM_REG_MAX * SEM_REG_ENTRY + 4, 4);
      proc._writeI32(HDR_SEM_REGISTRY, reg);
    }
    return reg;
  }

  function regEntry(reg, i) { return reg + 4 + i * SEM_REG_ENTRY; }

  function regFind(reg, nameBytes) {
    for (let i = 0; i < SEM_REG_MAX; i += 1) {
      const e = regEntry(reg, i);
      if (proc._readI32(e + REG_STATE) !== 1) continue;
      if (proc._readI32(e + REG_UNLINKED) !== 0) continue;
      if (proc._readI32(e + REG_NAMELEN) !== nameBytes.length) continue;
      const mem = new Uint8Array(proc.memory.buffer);
      let same = true;
      for (let j = 0; j < nameBytes.length; j += 1) {
        if (mem[e + REG_NAME + j] !== nameBytes[j]) { same = false; break; }
      }
      if (same) return e;
    }
    return 0;
  }

  function regFreeSlot(reg) {
    for (let i = 0; i < SEM_REG_MAX; i += 1) {
      const e = regEntry(reg, i);
      if (proc._readI32(e + REG_STATE) === 0) return e;
    }
    return 0;
  }

  function regBySem(reg, s) {
    for (let i = 0; i < SEM_REG_MAX; i += 1) {
      const e = regEntry(reg, i);
      if (proc._readI32(e + REG_STATE) === 1 && e + REG_SEM === s) return e;
    }
    return 0;
  }

  const shims = {
    // -- threads --
    pthread_create(threadPtr, attrPtr, startSlot, arg) {
      if (scheduler.hostDriving) {
        throw new Error(
          'tinyc: pthread_create: the host context cannot create ' +
          'a thread (threads design §4.1)');
      }
      if (!proc._jspi) throw jspiError('pthread_create');
      let detached = false;
      if (attrPtr) {
        const ds = proc._readI32(attrPtr);
        if (ds !== 0 && ds !== 1) return EINVAL;
        detached = ds === 1;
      }
      let id;
      try {
        id = proc._createThread(startSlot | 0, arg | 0, detached);
      } catch (err) {
        return EAGAIN;
      }
      proc._writeI32(threadPtr, id);
      return 0;
    },
    pthread_join(targetId, retvalPtr) {
      const thread = cur();
      const target = scheduler.threads.get(targetId | 0);
      if (!target) {
        // A reaped record leaves a tombstone when the reap was
        // a join: the design's table gives EINVAL for an
        // already-joined thread, ESRCH only for an id that
        // never existed (§6.2). Ids are never reused, so the
        // tombstone is exact.
        return scheduler.joinedIds.has(targetId | 0) ? EINVAL : ESRCH;
      }
      if (target === thread) return EDEADLK;
      if (target.detached || target.joined) return EINVAL;
      target.joined = true;
      const finish = () => {
        if (retvalPtr) proc._writeI32(retvalPtr, target.exitValue);
        scheduler.joinedIds.add(target.id);
        scheduler._reapThread(target);
        return 0;
      };
      if (target.state === 'exited') return finish();
      target.joiners.push(thread);
      return scheduler.park(thread, { kind: 'join', target })
        .then(() => finish());
    },
    pthread_detach(targetId) {
      const target = scheduler.threads.get(targetId | 0);
      if (!target) return ESRCH;
      if (target.detached) return EINVAL;
      target.detached = true;
      if (target.state === 'exited') scheduler._reapThread(target);
      return 0;
    },
    pthread_self() {
      return scheduler.actingThread().id;
    },
    pthread_equal(a, b) {
      return a === b ? 1 : 0;
    },
    pthread_exit(value) {
      if (scheduler.hostDriving) {
        throw new Error(
          'tinyc: pthread_exit: the host context has no thread ' +
          'to exit (threads design §4.1)');
      }
      throw new ThreadExitSignal(value | 0);
    },

    // -- thread attributes: detach state is honored; the rest
    // round-trip without effect (§6.2) --
    pthread_attr_init(attr) {
      // The header's pthread_attr_t is four words: detachstate
      // plus three reserved. Writing past it corrupts the
      // caller's frame — the object layout is the ABI.
      proc._writeI32(attr, 0);
      proc._writeI32(attr + 4, 0);
      proc._writeI32(attr + 8, 0);
      proc._writeI32(attr + 12, 0);
      return 0;
    },
    pthread_attr_destroy() { return 0; },
    pthread_attr_setdetachstate(attr, state) {
      if (state !== 0 && state !== 1) return EINVAL;
      proc._writeI32(attr, state);
      return 0;
    },
    pthread_attr_getdetachstate(attr, out) {
      proc._writeI32(out, proc._readI32(attr));
      return 0;
    },

    // -- mutexes --
    pthread_mutex_init(m, attrPtr) {
      let kind = 0;
      if (attrPtr) {
        kind = proc._readI32(attrPtr);
        if (kind < 0 || kind > 2) return EINVAL;
      }
      proc._writeI32(m + MUTEX_STATE, 0);
      proc._writeI32(m + MUTEX_OWNER, 0);
      proc._writeI32(m + MUTEX_COUNT, 0);
      proc._writeI32(m + MUTEX_KIND, kind);
      return 0;
    },
    pthread_mutex_destroy(m) {
      if (proc._readI32(m + MUTEX_KIND) === -1) return EINVAL;
      if (proc._readI32(m + MUTEX_STATE) !== 0) return EBUSY;
      const q = scheduler.mutexQueues.get(m);
      if (q && q.some((t) => t.state === 'blocked')) return EBUSY;
      proc._writeI32(m + MUTEX_KIND, -1);
      return 0;
    },
    pthread_mutex_lock(m) {
      return mutexLockLoop(cur(), m, null);
    },
    pthread_mutex_trylock(m) {
      const thread = cur();
      const kind = proc._readI32(m + MUTEX_KIND);
      if (kind === -1) return EINVAL;
      if (proc._readI32(m + MUTEX_STATE) === 0) {
        proc._writeI32(m + MUTEX_STATE, 1);
        proc._writeI32(m + MUTEX_OWNER, thread.id);
        proc._writeI32(m + MUTEX_COUNT, 1);
        return 0;
      }
      if (proc._readI32(m + MUTEX_OWNER) === thread.id && kind === 2) {
        const count = proc._readI32(m + MUTEX_COUNT);
        if (count >= 0x7fffffff) return EDEADLK;
        proc._writeI32(m + MUTEX_COUNT, count + 1);
        return 0;
      }
      return EBUSY;
    },
    pthread_mutex_timedlock(m, abstimePtr) {
      return mutexLockLoop(cur(), m, abstimeToDateMs(proc, abstimePtr));
    },
    pthread_mutex_unlock(m) {
      const thread = cur();
      const rc = mutexRelease(ctx, thread, m);
      if (rc === 0) mutexWakeOne(ctx, m);
      return rc;
    },
    pthread_mutexattr_init(attr) { proc._writeI32(attr, 0); return 0; },
    pthread_mutexattr_destroy() { return 0; },
    pthread_mutexattr_settype(attr, type) {
      if (type < 0 || type > 2) return EINVAL;
      proc._writeI32(attr, type);
      return 0;
    },
    pthread_mutexattr_gettype(attr, out) {
      proc._writeI32(out, proc._readI32(attr));
      return 0;
    },

    // -- condition variables --
    pthread_cond_init(c, attrPtr) {
      let clock = 0;
      if (attrPtr) {
        clock = proc._readI32(attrPtr);
        if (clock !== 0 && clock !== 1) return EINVAL;
      }
      proc._writeI32(c + COND_SEQ, 0);
      proc._writeI32(c + COND_WAITERS, 0);
      proc._writeI32(c + COND_CLOCK, clock);
      proc._writeI32(c + 12, 0);
      return 0;
    },
    pthread_cond_destroy(c) {
      if (proc._readI32(c + COND_WAITERS) > 0) return EBUSY;
      const q = scheduler.condQueues.get(c);
      if (q && q.some((t) => t.state === 'blocked')) return EBUSY;
      return 0;
    },
    pthread_cond_wait(c, m) {
      return condWaitImpl(cur(), c, m, null);
    },
    pthread_cond_timedwait(c, m, abstimePtr) {
      const thread = cur();
      // The abstime is converted once, at entry, against the
      // cond's clock (§6.4), into the Date.now() frame the
      // scheduler's timers run in: CLOCK_REALTIME abstimes are
      // already epoch milliseconds; CLOCK_MONOTONIC abstimes
      // are in the performance clock's milliseconds.
      const sec = proc._readI32(abstimePtr);
      const nsec = proc._readI32(abstimePtr + 4);
      const abstimeMs = sec * 1000 + nsec / 1e6;
      const clock = proc._readI32(c + COND_CLOCK);
      const deadlineMs = clock === 1
        ? Date.now() + (abstimeMs - performance.now())
        : abstimeMs;
      return condWaitImpl(thread, c, m, deadlineMs);
    },
    pthread_cond_signal(c) {
      proc._writeI32(c + COND_SEQ, proc._readI32(c + COND_SEQ) + 1);
      const waiter = scheduler.dequeue(scheduler.condQueues, c);
      if (waiter) transferCondWaiter(ctx, waiter);
      return 0;
    },
    pthread_cond_broadcast(c) {
      proc._writeI32(c + COND_SEQ, proc._readI32(c + COND_SEQ) + 1);
      let waiter;
      while ((waiter = scheduler.dequeue(scheduler.condQueues, c))) {
        transferCondWaiter(ctx, waiter);
      }
      return 0;
    },
    pthread_condattr_init(attr) { proc._writeI32(attr, 0); return 0; },
    pthread_condattr_destroy() { return 0; },
    pthread_condattr_setclock(attr, clock) {
      if (clock !== 0 && clock !== 1) return EINVAL;
      proc._writeI32(attr, clock);
      return 0;
    },
    pthread_condattr_getclock(attr, out) {
      proc._writeI32(out, proc._readI32(attr));
      return 0;
    },

    // -- once --
    pthread_once(ctrl, initSlot) {
      const thread = cur();
      const state = proc._readI32(ctrl);
      if (state === 2) return 0;
      if (state === 0) {
        proc._writeI32(ctrl, 1);
        const fn = proc.table.get(initSlot);
        if (typeof fn === 'function') fn();
        proc._writeI32(ctrl, 2);
        const q = scheduler.onceQueues.get(ctrl);
        if (q) {
          for (const w of q.splice(0)) scheduler.wake(w, 'once');
        }
        return 0;
      }
      scheduler.enqueue(scheduler.onceQueues, ctrl, thread);
      return scheduler.park(thread, { kind: 'once', addr: ctrl })
        .then(() => 0);
    },

    // -- spin locks --
    pthread_spin_init(s) { proc._writeI32(s, 0); return 0; },
    pthread_spin_destroy(s) {
      return proc._readI32(s) !== 0 ? EBUSY : 0;
    },
    pthread_spin_lock(s) {
      const thread = scheduler.actingThread();
      const spin = () => {
        const view = new Int32Array(proc.memory.buffer);
        let budget = SPIN_BUDGET;
        while (budget-- > 0) {
          if (Atomics.compareExchange(view, s / 4, 0, 1) === 0) return 0;
        }
        // §4.4: the budget is exhausted — yield and resume
        // spinning when next selected.
        return scheduler.yieldThread(thread).then(() => spin());
      };
      return spin();
    },
    pthread_spin_trylock(s) {
      const view = new Int32Array(proc.memory.buffer);
      return Atomics.compareExchange(view, s / 4, 0, 1) === 0 ? 0 : EBUSY;
    },
    pthread_spin_unlock(s) {
      const view = new Int32Array(proc.memory.buffer);
      Atomics.store(view, s / 4, 0);
      return 0;
    },

    // -- thread-local storage (pthread_key) --
    pthread_key_create(keyPtr, dtorSlot) {
      const word = proc._readI32(HDR_KEY_COUNTER);
      if (word >= PTHREAD_KEYS_MAX) return EAGAIN;
      proc._writeI32(HDR_KEY_COUNTER, word + 1);
      scheduler.keyDtors[word] = dtorSlot | 0;
      scheduler.keyLive[word] = true;
      proc._writeI32(keyPtr, word);
      return 0;
    },
    pthread_key_delete(key) {
      key |= 0;
      if (key < 0 || key >= PTHREAD_KEYS_MAX || !scheduler.keyLive[key]) {
        return EINVAL;
      }
      scheduler.keyLive[key] = false;
      scheduler.keyDtors[key] = 0;
      return 0;
    },
    pthread_setspecific(key, value) {
      key |= 0;
      if (key < 0 || key >= PTHREAD_KEYS_MAX || !scheduler.keyLive[key]) {
        return EINVAL;
      }
      const thread = scheduler.actingThread();
      proc._writeI32(keyArray(thread) + key * 4, value | 0);
      return 0;
    },
    pthread_getspecific(key) {
      key |= 0;
      if (key < 0 || key >= PTHREAD_KEYS_MAX || !scheduler.keyLive[key]) {
        return 0;
      }
      const thread = scheduler.actingThread();
      return proc._readI32(keyArray(thread) + key * 4);
    },

    // -- semaphores (§6.7) --
    sem_init(s, pshared, value) {
      value |= 0;
      if (value < 0 || value > SEM_VALUE_MAX) return semFail(EINVAL);
      proc._writeI32(s + SEM_VALUE, value);
      proc._writeI32(s + SEM_WAITERS, 0);
      proc._writeI32(s + SEM_PSHARED, pshared | 0);
      proc._writeI32(s + SEM_STATE, 0);
      return 0;
    },
    sem_destroy(s) {
      if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
      if (proc._readI32(s + SEM_WAITERS) > 0) return semFail(EBUSY);
      const q = scheduler.semQueues.get(s);
      if (q && q.some((t) => t.state === 'blocked')) return semFail(EBUSY);
      proc._writeI32(s + SEM_STATE, -1);
      return 0;
    },
    sem_wait(s) {
      const thread = scheduler.actingThread();
      return semWaitLoop(thread, s, null);
    },
    sem_trywait(s) {
      if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
      if (proc._readI32(s + SEM_VALUE) <= 0) return semFail(EAGAIN);
      proc._writeI32(s + SEM_VALUE, proc._readI32(s + SEM_VALUE) - 1);
      return 0;
    },
    sem_timedwait(s, abstimePtr) {
      const thread = scheduler.actingThread();
      return semWaitLoop(thread, s, abstimeToDateMs(proc, abstimePtr));
    },
    sem_post(s) {
      if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
      if (proc._readI32(s + SEM_VALUE) >= SEM_VALUE_MAX) {
        return semFail(EOVERFLOW);
      }
      proc._writeI32(s + SEM_VALUE, proc._readI32(s + SEM_VALUE) + 1);
      const waiter = scheduler.dequeue(scheduler.semQueues, s);
      if (waiter) scheduler.wake(waiter, 'sem');
      return 0;
    },
    sem_getvalue(s, svalPtr) {
      if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
      const v = proc._readI32(s + SEM_VALUE);
      // POSIX leaves the value with waiters blocked open
      // (zero, or negative by waiter count); zero is what a
      // caller can act on either way.
      proc._writeI32(svalPtr, v > 0 ? v : 0);
      return 0;
    },
    sem_open(namePtr, oflag, vaPtr) {
      const O_CREAT = 0o100, O_EXCL = 0o200;
      const name = proc._readCString(namePtr);
      const nameBytes = new TextEncoder().encode(name);
      if (nameBytes.length === 0) return semFail(EINVAL);
      if (nameBytes.length > SEM_NAME_BYTES - 1) return semFail(ENAMETOOLONG);
      const reg = semRegistry(true);
      const found = regFind(reg, nameBytes);
      if (found) {
        if ((oflag & (O_CREAT | O_EXCL)) === (O_CREAT | O_EXCL)) {
          return semFail(EEXIST);
        }
        proc._writeI32(found + REG_REFS, proc._readI32(found + REG_REFS) + 1);
        return found + REG_SEM;
      }
      if (!(oflag & O_CREAT)) return semFail(ENOENT);
      // The variadic tail rides the va area like every other
      // variadic import: mode, then the initial value.
      const mode = proc._readI32(vaPtr);
      void mode; // the namespace has no permission bits to keep
      const value = proc._readI32(vaPtr + 4);
      if (value < 0 || value > SEM_VALUE_MAX) return semFail(EINVAL);
      const e = regFreeSlot(reg);
      if (!e) return semFail(ENOSPC);
      proc._writeI32(e + REG_STATE, 1);
      proc._writeI32(e + REG_REFS, 1);
      proc._writeI32(e + REG_UNLINKED, 0);
      proc._writeI32(e + REG_NAMELEN, nameBytes.length);
      proc._writeI32(e + REG_SEM + SEM_VALUE, value);
      proc._writeI32(e + REG_SEM + SEM_WAITERS, 0);
      proc._writeI32(e + REG_SEM + SEM_PSHARED, 1);
      proc._writeI32(e + REG_SEM + SEM_STATE, 0);
      const mem = new Uint8Array(proc.memory.buffer);
      mem.set(nameBytes, e + REG_NAME);
      mem[e + REG_NAME + nameBytes.length] = 0;
      return e + REG_SEM;
    },
    sem_close(s) {
      const reg = semRegistry(false);
      const e = reg ? regBySem(reg, s) : 0;
      if (!e) return semFail(EINVAL);
      const refs = proc._readI32(e + REG_REFS) - 1;
      proc._writeI32(e + REG_REFS, refs);
      if (refs <= 0 && proc._readI32(e + REG_UNLINKED) !== 0) {
        proc._writeI32(e + REG_STATE, 0);
      }
      return 0;
    },
    sem_unlink(namePtr) {
      const nameBytes = new TextEncoder().encode(proc._readCString(namePtr));
      const reg = semRegistry(false);
      const e = reg ? regFind(reg, nameBytes) : 0;
      if (!e) return semFail(ENOENT);
      if (proc._readI32(e + REG_REFS) > 0) {
        // The name goes now; the object lives until its last
        // close, exactly POSIX's rule.
        proc._writeI32(e + REG_UNLINKED, 1);
      } else {
        proc._writeI32(e + REG_STATE, 0);
      }
      return 0;
    },

    // -- read-write locks (§6.8) --
    pthread_rwlock_init(rw, attrPtr) {
      // Initialization writes the whole object, as mutex
      // initialization does in this layer; reinitializing a
      // lock in use is undefined in POSIX and no attempt is
      // made to detect it.
      void attrPtr; // pshared has no second scope to select
      proc._writeI32(rw + RW_STATE, 0);
      proc._writeI32(rw + RW_WRITER, 0);
      proc._writeI32(rw + RW_WAITERS, 0);
      proc._writeI32(rw + RW_KIND, 0);
      return 0;
    },
    pthread_rwlock_destroy(rw) {
      if (proc._readI32(rw + RW_KIND) === -1) return EINVAL;
      if (proc._readI32(rw + RW_STATE) !== 0 ||
          proc._readI32(rw + RW_WAITERS) !== 0) return EBUSY;
      proc._writeI32(rw + RW_KIND, -1);
      return 0;
    },
    pthread_rwlock_rdlock(rw) {
      const thread = scheduler.actingThread();
      return rwLockLoop(thread, rw, false, null);
    },
    pthread_rwlock_tryrdlock(rw) {
      const thread = scheduler.actingThread();
      const got = rwTryAcquire(thread, rw, false);
      return got === null ? EBUSY : got;
    },
    pthread_rwlock_timedrdlock(rw, abstimePtr) {
      const thread = scheduler.actingThread();
      return rwLockLoop(thread, rw, false, abstimeToDateMs(proc, abstimePtr));
    },
    pthread_rwlock_wrlock(rw) {
      const thread = scheduler.actingThread();
      return rwLockLoop(thread, rw, true, null);
    },
    pthread_rwlock_trywrlock(rw) {
      const thread = scheduler.actingThread();
      const got = rwTryAcquire(thread, rw, true);
      return got === null ? EBUSY : got;
    },
    pthread_rwlock_timedwrlock(rw, abstimePtr) {
      const thread = scheduler.actingThread();
      return rwLockLoop(thread, rw, true, abstimeToDateMs(proc, abstimePtr));
    },
    pthread_rwlock_unlock(rw) {
      const thread = scheduler.actingThread();
      if (proc._readI32(rw + RW_KIND) === -1) return EINVAL;
      const state = proc._readI32(rw + RW_STATE);
      if (state === -1) {
        if (proc._readI32(rw + RW_WRITER) !== thread.id) return EPERM;
        proc._writeI32(rw + RW_WRITER, 0);
        proc._writeI32(rw + RW_STATE, 0);
        rwWakeNext(rw);
        return 0;
      }
      if (state > 0) {
        proc._writeI32(rw + RW_STATE, state - 1);
        if (state - 1 === 0) rwWakeNext(rw);
        return 0;
      }
      return EINVAL;
    },
    pthread_rwlockattr_init(attrPtr) {
      proc._writeI32(attrPtr, 0);
      return 0;
    },
    pthread_rwlockattr_destroy(attrPtr) {
      void attrPtr;
      return 0;
    },
    pthread_rwlockattr_setpshared(attrPtr, pshared) {
      if (pshared !== 0 && pshared !== 1) return EINVAL;
      proc._writeI32(attrPtr, pshared);
      return 0;
    },
    pthread_rwlockattr_getpshared(attrPtr, psharedPtr) {
      proc._writeI32(psharedPtr, proc._readI32(attrPtr));
      return 0;
    },

    // -- barriers (§6.9) --
    pthread_barrier_init(b, attrPtr, count) {
      count |= 0;
      if (count <= 0) return EINVAL;
      void attrPtr; // pshared has no second scope to select
      proc._writeI32(b + BAR_COUNT, count);
      proc._writeI32(b + BAR_SEQ, 0);
      proc._writeI32(b + BAR_WAITERS, 0);
      proc._writeI32(b + BAR_STATE, 0);
      return 0;
    },
    pthread_barrier_destroy(b) {
      if (proc._readI32(b + BAR_STATE) === -1 ||
          proc._readI32(b + BAR_COUNT) === 0) return EINVAL;
      if (proc._readI32(b + BAR_WAITERS) !== 0) return EBUSY;
      proc._writeI32(b + BAR_STATE, -1);
      return 0;
    },
    async pthread_barrier_wait(b) {
      const thread = scheduler.actingThread();
      if (proc._readI32(b + BAR_STATE) === -1 ||
          proc._readI32(b + BAR_COUNT) === 0) return EINVAL;
      const count = proc._readI32(b + BAR_COUNT);
      const seq = proc._readI32(b + BAR_SEQ) + 1;
      proc._writeI32(b + BAR_SEQ, seq);
      if (seq % count === 0) {
        // The last arrival of the round releases everyone
        // queued for it; the sequence word has already moved
        // past the round, so a released thread that re-enters
        // at once lands in the next round.
        for (;;) {
          const waiter = scheduler.dequeue(scheduler.barrierQueues, b);
          if (!waiter) break;
          scheduler.wake(waiter, 'barrier');
        }
        return -1; // PTHREAD_BARRIER_SERIAL_THREAD
      }
      proc._writeI32(b + BAR_WAITERS, proc._readI32(b + BAR_WAITERS) + 1);
      scheduler.enqueue(scheduler.barrierQueues, b, thread);
      await scheduler.park(thread, { kind: 'barrier', addr: b });
      proc._writeI32(b + BAR_WAITERS, proc._readI32(b + BAR_WAITERS) - 1);
      return 0;
    },
    pthread_barrierattr_init(attrPtr) {
      proc._writeI32(attrPtr, 0);
      return 0;
    },
    pthread_barrierattr_destroy(attrPtr) {
      void attrPtr;
      return 0;
    },
    pthread_barrierattr_setpshared(attrPtr, pshared) {
      if (pshared !== 0 && pshared !== 1) return EINVAL;
      proc._writeI32(attrPtr, pshared);
      return 0;
    },
    pthread_barrierattr_getpshared(attrPtr, psharedPtr) {
      proc._writeI32(psharedPtr, proc._readI32(attrPtr));
      return 0;
    },

    // -- scheduling --
    sched_yield() {
      const thread = scheduler.current;
      if (thread instanceof ThreadRecord && !scheduler.hostDriving) {
        return scheduler.yieldThread(thread);
      }
      return 0;
    },
    ...schedShims,
  };

  /** §6.4: a signal moves the cond queue's head to its mutex's
   *  queue — the waiter contends for the mutex as any locker
   *  and its wait returns only once it holds it. When the mutex
   *  is free the waiter is simply made runnable. */
  function transferCondWaiter(ctx2, waiter) {
    const m = waiter.waitInfo.mutex;
    waiter.waitInfo = { kind: 'mutex', addr: m };
    if (proc._readI32(m + MUTEX_STATE) === 0) {
      scheduler.wake(waiter, 'cond');
    } else {
      proc._writeI32(m + MUTEX_STATE, 2);
      scheduler.enqueue(scheduler.mutexQueues, m, waiter);
    }
  }

  return shims;
}


/** The pthread surface names, for the coordinator's binding
 *  set. Kept beside the implementations; a name missing here
 *  would surface as an unresolved import in the real tier. */
export const PTHREAD_SURFACE_NAMES = [
  'pthread_create', 'pthread_join', 'pthread_detach',
  'pthread_self', 'pthread_equal', 'pthread_exit',
  'pthread_attr_init', 'pthread_attr_destroy',
  'pthread_attr_setdetachstate', 'pthread_attr_getdetachstate',
  'pthread_mutex_init', 'pthread_mutex_destroy',
  'pthread_mutex_lock', 'pthread_mutex_trylock',
  'pthread_mutex_timedlock', 'pthread_mutex_unlock',
  'pthread_mutexattr_init', 'pthread_mutexattr_destroy',
  'pthread_mutexattr_settype', 'pthread_mutexattr_gettype',
  'pthread_cond_init', 'pthread_cond_destroy',
  'pthread_cond_wait', 'pthread_cond_timedwait',
  'pthread_cond_signal', 'pthread_cond_broadcast',
  'pthread_condattr_init', 'pthread_condattr_destroy',
  'pthread_condattr_setclock', 'pthread_condattr_getclock',
  'pthread_once',
  'pthread_spin_init', 'pthread_spin_destroy',
  'pthread_spin_lock', 'pthread_spin_trylock',
  'pthread_spin_unlock',
  'pthread_key_create', 'pthread_key_delete',
  'pthread_setspecific', 'pthread_getspecific',
  'sched_yield',
  'sched_get_priority_max', 'sched_get_priority_min',
  'sched_getaffinity', 'sched_getparam', 'sched_getscheduler',
  'sched_rr_get_interval', 'sched_setaffinity',
  'sched_setparam', 'sched_setscheduler',
  'sem_init', 'sem_destroy', 'sem_wait', 'sem_trywait',
  'sem_timedwait', 'sem_post', 'sem_getvalue',
  'sem_open', 'sem_close', 'sem_unlink',
  'pthread_rwlock_init', 'pthread_rwlock_destroy',
  'pthread_rwlock_rdlock', 'pthread_rwlock_tryrdlock',
  'pthread_rwlock_timedrdlock', 'pthread_rwlock_wrlock',
  'pthread_rwlock_trywrlock', 'pthread_rwlock_timedwrlock',
  'pthread_rwlock_unlock',
  'pthread_rwlockattr_init', 'pthread_rwlockattr_destroy',
  'pthread_rwlockattr_setpshared', 'pthread_rwlockattr_getpshared',
  'pthread_barrier_init', 'pthread_barrier_destroy',
  'pthread_barrier_wait',
  'pthread_barrierattr_init', 'pthread_barrierattr_destroy',
  'pthread_barrierattr_setpshared', 'pthread_barrierattr_getpshared',
];

/** The real-tier coordinator's pthread set: the coordinator's
 *  replicas exist so layout, GOT and lifecycle have a local
 *  instance (§5.1) — they never run program code, so these
 *  shims only satisfy binding. A call means an init ran on
 *  the coordinator that reached for a thread primitive,
 *  which the tier does not support; it fails by name. */
export function createCoordinatorPthreadShims() {
  const shims = {};
  for (const name of PTHREAD_SURFACE_NAMES) {
    shims[name] = () => {
      throw new Error(
        `tinyc: ${name}: a thread primitive was reached on the ` +
        `coordinator's replica, which never runs program code ` +
        `(threads design §5.1)`);
    };
  }
  return shims;
}

// ======================================================================
// The real tier: worker-side runtime (threads design §5)
// ======================================================================
//
// A thread worker holds replicas of the process's modules over
// the shared memory: its own table (a layout copy — slot
// numbers are the function-pointer values, equal across
// threads), its own GOT globals, its own shim set. It never
// runs a module's init for a module the primary context
// initialized; for a module it loads itself as the §5.4
// requester, it runs init once every replica exists.
//
// Blocking is a bounded poll (§5.3): wait on the primitive's
// word with a few-millisecond timeout, and on each iteration
// service whatever the coordinator posted — load tasks and,
// for the main thread's worker, host callExport requests. A
// running worker therefore services loads at its next shim
// call or wait point, which is the design's stated pause.

const CB_LOAD_SEQ = 0, CB_ACKS_DONE = 4, CB_LOAD_DONE = 8,
  CB_TASK_ADDR = 12, CB_CALL_SEQ = 16, CB_CALL_TASK_ADDR = 20,
  CB_CALL_DONE = 24, CB_STDIN_CURSOR = 28, CB_STDIN_ADDR = 32,
  CB_STDIN_LEN = 36, CB_LOAD_FAILED = 40;
const TR_STATE = 0, TR_EXIT = 4, TR_ACK = 8, TR_DETACHED = 12,
  TR_JOIN_CLAIMED = 16;
// The thread-record directory (§6.6): a block table of
// DIR_BLOCKS pointers in shared memory; each block holds
// DIR_BLOCK_TIDS record addresses (32 KiB). A block is
// reserved, zeroed and published by CAS on first use, so a
// reader that sees a pointer sees a zeroed block. The
// arithmetic cap is DIR_BLOCKS * DIR_BLOCK_TIDS =
// 33,554,432 cumulative thread ids.
const DIR_BLOCK_TIDS = 8192, DIR_BLOCKS = 4096;
// The host-call proxy block (§5.7): one per thread, reserved
// from the shared allocator on the thread's first proxied
// call. Scalars cross in the args/result words; pointer
// arguments are plain addresses into the shared memory,
// which the coordinator dereferences itself.
const PX_STATE = 0,        // futex word: PX_IDLE/PX_REQUEST/PX_DONE
  PX_GEN = 4,              // generation counter
  PX_STATUS = 8,           // at PX_DONE: PX_OK or PX_ERROR
  PX_NARGS = 12,
  PX_RESTYPE = 16,         // result type code, 0 = none
  PX_ARGTYPES = 20,        // PX_MAXARGS type-code bytes
  PX_NAMELEN = 36,
  PX_NAME = 40,            // PX_NAME_MAX bytes: "module.name"
  PX_ERRLEN = 168,
  PX_ERR = 172,            // PX_ERR_MAX bytes of error text
  PX_ARGS = 688,           // PX_MAXARGS 8-byte argument words
  PX_RESULT = 816;         // one 8-byte result word
const PX_SIZE = 1024, PX_MAXARGS = 16,
  PX_NAME_MAX = 128, PX_ERR_MAX = 512;
const PX_IDLE = 0, PX_REQUEST = 1, PX_DONE = 2;
const PX_OK = 0, PX_ERROR = 1;
const PX_TYPE_CODES = { i32: 1, i64: 2, f32: 3, f64: 4 };
// The net-request block: the channel a worker's JS-module
// replicas send transport operations (fetch / WebSocket) to
// the coordinator through. One per thread, reserved from the
// region allocator on first use. Same shape discipline as the
// PX block: a state word the worker waits on (servicing load
// tasks while it waits), a JSON descriptor the coordinator
// reads, a JSON result the coordinator writes; bulk bytes
// (request bodies, response bodies, messages) move through
// the shared memory itself, addressed by the descriptor.
const NET_STATE = 0,       // futex word: NET_IDLE/NET_REQUEST/NET_DONE
  NET_OP = 4,              // operation code (see rtNetServices)
  NET_DESC = 8,            // descriptor JSON address
  NET_DESCLEN = 12,        // descriptor JSON length
  NET_RESULT = 16,         // result JSON address (coordinator-allocated)
  NET_RESULTLEN = 20;      // result JSON length
const NET_SIZE = 256;
const NET_IDLE = 0, NET_REQUEST = 1, NET_DONE = 2;
// The thread-region allocator (§3.1): exact-size free lists
// for the regions a thread owns — its record, its key array,
// its per-module stacks and TLS areas — whose sizes are
// fixed per class. A class table in shared memory maps
// (size, align) to a free-list head stored in the first word
// of each free block; every list operation runs under the
// allocator spin lock (the header word at [520, 524), §5.6),
// the same lock the shim allocator mutates under. A miss
// carves a fresh region from the bump frontier. Module
// statics are not served here: they keep the never-freed
// reserveStatic path. Blocks of REGION_ZERO_MAX bytes or
// less are handed out zeroed; stack regions are handed out
// with unspecified contents, as a fresh stack is.
const REGION_CLASSES = 64;
const REGION_TABLE_SIZE = 16 + REGION_CLASSES * 16;
const REGION_ZERO_MAX = 4096;
const ALLOC_LOCK_WORD = 520;
const POLL_MS = 4;
const RT_DEFAULT_TYPE = { params: ['i32', 'i32', 'i32', 'i32'], results: ['i32'] };
const rtEncoder = new TextEncoder();
const rtDecoder = new TextDecoder();

function isExitSignal(err) {
  return err instanceof ShimExit ||
    (err && (err.name === 'ShimExit' || err.name === 'WasiExit') &&
     typeof err.exitCode === 'number');
}

export function startThreadWorker(boot, helpers, port) {
  const rt = {
    boot, helpers, port,
    memory: boot.memory,
    table: new WebAssembly.Table({ initial: 2, element: 'anyfunc' }),
    holder: null,
    records: new Map(),      // canonical -> replica record
    byHandle: new Map(),     // handle -> replica record
    byName: new Map(),       // unit file name -> replica record
                             // (first loaded wins, as on the
                             // coordinator: see _registerModuleName)
    got: new Map(),          // 'kind:name' -> { global, definer, offset }
    symbols: new Map(),      // name -> { wrec, entry }
    slotDesc: new Map(),     // slot -> descriptor
    lastTaskSeq: 0,
    lastCallSeq: 0,
    lastTask: null,          // { seq, requester, handle, failed, error }
    pendingMainSp: [],       // tasks whose baked tops the main
                             // replica still has to adopt
    my: {
      id: boot.threadId,
      recordAddr: boot.recordAddr,
      keyArrayAddr: boot.keyArrayAddr || 0,
      proxyAddr: 0,            // §5.7 proxy block, reserved lazily
      netAddr: 0,              // net-request block, reserved lazily
      regions: boot.regions || {}, // canonical -> { stackBase, tlsArea }
    },
    hostImports: new Set(boot.hostImports ?? []), // "module.name" keys
    joined: new Set(),
    detachedLocal: new Set(),
    dlerror: '',
    mainCanonical: null,
    alloc: null,             // { reserve(size, align) }
    shimEnv: null,           // module name -> { name -> fn }
    importTypesCache: new Map(),
  };
  rt.holder = { memory: rt.memory, instance: null };
  rt.readI32 = (addr) => new DataView(rt.memory.buffer).getInt32(addr, true);
  rt._readI32 = rt.readI32;
  rt.writeI32 = (addr, v) =>
    new DataView(rt.memory.buffer).setInt32(addr, v | 0, true);
  rt.view = () => new Int32Array(rt.memory.buffer);

  // -- shim universe (this worker's own set, §5.1) --
  const byteIO = {
    out: (bytes) => port.postMessage(
      { type: 'io', stream: 'out', bytes: new Uint8Array(bytes) }),
    err: (bytes) => port.postMessage(
      { type: 'io', stream: 'err', bytes: new Uint8Array(bytes) }),
    in: () => rtStdinPull(rt),
  };
  // One error-number state for this worker's shim sets: the
  // default set owns the guest's errno cell, and the pthread
  // set's semaphore functions record their failures into the
  // same state (each worker is one thread, so the state is
  // the thread's errno, as it should be).
  const errnoState = { value: 0, cell: 0 };
  // The resolver error number (h_errno) rides beside it, one
  // state for this thread, owned by the default set.
  const hErrnoState = { value: 0, cell: 0 };
  const def = createDefaultShims({
    memory: () => rt.memory,
    holder: rt.holder,
    io: byteIO,
    env: boot.env ?? {},
    memoryAllocator: true,
    processTable: rt.table,
    errnoState,
    hErrnoState,
    fileSystem: workerFileSystem(rt),
    fileShimsFactory: helpers.fileShimsFactory ?? null,
  });
  rt.errnoState = errnoState;
  rt.hErrnoState = hErrnoState;
  rt.alloc = { reserve: (size, align) => def.reserveStatic(size, align) };
  const shimCtx = helpers.createShimContext(rt.holder, byteIO);
  const wasi = helpers.createWasiShim(
    { args: boot.args, env: boot.env, stdin: new Uint8Array(0) },
    rt.holder, byteIO);
  const pthreadEnv = createRealPthreadShims(rt);
  const dlfcnEnv = createWorkerDlfcn(rt);
  rt.shimEnv = {
    env: { ...def.env, ...pthreadEnv, ...dlfcnEnv },
    wasi_snapshot_preview1: wasi,
  };
  // The transport shims (tinyc_xport_*) exist in this worker's
  // shim set like any other, but their state is the process's
  // one transport state, which lives with the coordinator:
  // every call forwards through the net-request channel (op 8)
  // with its plain scalar arguments — pointers name the shared
  // memory — and the coordinator's shim set executes it. The
  // wait is the channel's ordinary one (load tasks serviced
  // while parked), so the caller observes a synchronous call.
  for (const name of Object.keys(rt.shimEnv.env)) {
    if (name.startsWith('tinyc_xport_')) {
      rt.shimEnv.env[name] = (...args) => {
        const r = rtNetCall(rt, 8, { name, args });
        // A failed call records its error number in the
        // executing (coordinator's) set; take it back into
        // this thread's set, so the guest's errno after the
        // call is the one the call recorded — as if the call
        // had run locally. Successful calls leave it alone,
        // as locally.
        if (r.ret === -1 && typeof r.errno === 'number') {
          def.errnoState.set(r.errno);
        }
        // The resolver twin: a forwarded gethostbyname that
        // failed (a null return) recorded its code in the
        // coordinator's h_errno; take that back the same way.
        // A successful lookup leaves this thread's h_errno
        // alone, as locally.
        if (name === 'tinyc_xport_gethostbyname' && r.ret === 0
            && typeof r.h_errno === 'number') {
          def.hErrnoState.set(r.h_errno);
        }
        return r.ret;
      };
    }
  }
  // The coroutine switches (tinyc_coro_*) suspend the calling
  // chain until another chain switches back, which needs the
  // JSPI-wrapped entry the coordinator's simulated tier runs
  // under; a worker's entry runs synchronously (see
  // rtRunMainEntry), so in this tier the pair is supplied as
  // a named-error stub: the first switch a guest attempts
  // fails by name instead of handing it a promise it would
  // read as a return value.
  for (const name of ['tinyc_coro_swap', 'tinyc_coro_switch']) {
    if (name in rt.shimEnv.env) {
      rt.shimEnv.env[name] = () => {
        throw new Error(
          `tinyc: ucontext: coroutine switching (${name}) requires ` +
          'a JSPI-wrapped entry (WebAssembly.promising), which ' +
          'the real thread tier does not provide');
      };
    }
  }
  rt.shimCtx = shimCtx;

  // -- boot: GOT, slots, replicas, per-thread state --
  // A failure here must reach the coordinator as a fault;
  // a worker that dies silently would leave it waiting.
  const wrecs = [];
  try {
  for (const g of boot.got) rtApplyGot(rt, g);
  for (const s of boot.slots) rtBuildSlot(rt, s);
  for (const m of boot.modules) wrecs.push(rtAddReplica(rt, m));
  for (const wrec of wrecs) rtEnsureRegions(rt, wrec);
  rtRefreshGotTls(rt);
  } catch (err) {
    port.postMessage({
      type: 'thread-fault',
      message: err && err.message ? err.message : String(err),
    });
    self.close();
    return;
  }

  const finishBootThreadExit = (value) => rtThreadExit(rt, value);
  try {
    if (boot.entry.kind === 'main') {
      rt.mainCanonical = boot.entry.canonical;
      // The main worker is the primary context for the initial
      // load: it runs the inits in load order (§5.4), then the
      // entry.
      for (const wrec of wrecs) rtRunInit(rt, wrec);
      const main = rt.records.get(boot.entry.canonical);
      rt.holder.instance = main.instance;
      const result = rtRunMainEntry(rt, main, boot.entry.runOptions);
      port.postMessage({ type: 'main-returned', result });
    } else {
      // A created thread: install its per-module stack tops and
      // TLS bases, then call the start routine through its own
      // table (§5.1). Replicas are not initialized here — the
      // primary context did that before this thread existed.
      for (const wrec of wrecs) rtInstallThreadState(rt, wrec);
      const fn = rt.table.get(boot.entry.slot);
      const value = fn(boot.entry.arg);
      finishBootThreadExit(value);
    }
  } catch (err) {
    if (err instanceof ThreadExitSignal) {
      finishBootThreadExit(err.value);
    } else if (isExitSignal(err)) {
      port.postMessage({ type: 'process-exit', code: err.exitCode | 0 });
      self.close();
    } else {
      port.postMessage({
        type: 'thread-fault',
        message: err && err.message ? err.message : String(err),
      });
      self.close();
    }
  }
}

/** stdin: the creation-time byte string sits in shared memory
 *  and is consumed through the control block's atomic cursor,
 *  so concurrent readers split it rather than duplicate it
 *  (§5.6). One pull claims at most a chunk. */
function rtStdinPull(rt) {
  const cb = rt.boot.controlAddr;
  const addr = rt.readI32(cb + CB_STDIN_ADDR);
  const len = rt.readI32(cb + CB_STDIN_LEN);
  if (!addr || len === 0) return null;
  const view = rt.view();
  const want = 4096;
  const start = Atomics.add(view, (cb + CB_STDIN_CURSOR) / 4, want);
  if (start >= len) return null;
  const take = Math.min(want, len - start);
  return new Uint8Array(rt.memory.buffer).slice(addr + start, addr + start + take);
}

function rtGotEntry(rt, kind, name) {
  const key = `${kind}:${name}`;
  let e = rt.got.get(key);
  if (!e) {
    e = {
      global: new WebAssembly.Global({ value: 'i32', mutable: true }, 0),
      definer: null, offset: 0,
    };
    rt.got.set(key, e);
  }
  return e;
}

/** Apply one GOT fill from the coordinator. First fill wins,
 *  mirroring the coordinator's own rule. */
function rtApplyGot(rt, g) {
  const e = rtGotEntry(rt, g.kind, g.name);
  if (g.kind === 'tls') {
    if (!e.definer) { e.definer = g.definer; e.offset = g.offset; }
  } else if (e.global.value === 0) {
    // A GOT global goes from zero to its fill exactly once,
    // as on the coordinator.
    e.global.value = g.value;
  }
}

function rtRefreshGotTls(rt) {
  for (const [key, e] of rt.got) {
    if (!key.startsWith('tls:') || !e.definer) continue;
    const definer = rt.records.get(e.definer);
    if (!definer) continue;
    e.global.value = rtTlsArea(rt, definer) + e.offset;
  }
}

/** Build the table slot a coordinator descriptor names, at the
 *  same index: a stub traps by name, a shim is this worker's
 *  own shim of that name (wrapped to the descriptor's type), a
 *  host function is a §5.7 proxy stub forwarding the call to
 *  the coordinator, where the function itself lives. */
function rtBuildSlot(rt, desc) {
  rt.slotDesc.set(desc.slot, desc);
  while (rt.table.length <= desc.slot) rt.table.grow(1);
  // A WebAssembly table holds only wasm functions: every
  // slot's JS function goes through the wrapper generator,
  // exactly as on the coordinator.
  const type = { params: desc.params, results: desc.results };
  let raw;
  if (desc.kind === 'shim') {
    raw = rt.shimEnv.env[desc.name] ??
      rt.shimEnv.wasi_snapshot_preview1[desc.name];
  } else if (desc.kind === 'host') {
    const key = `env.${desc.name}`;
    raw = (...args) => rtHostProxyCall(rt, key, type, args);
  }
  if (!raw) {
    raw = () => {
      throw new Error(`tinyc: call to unresolved function "${desc.name}"`);
    };
  }
  rt.table.set(desc.slot,
    rt.helpers.makeWrapperFunction(raw, type));
}

/** This thread's §5.7 proxy block, taken from the (PX_SIZE, 8)
 *  region class on first use and returned at the thread's
 *  exit (§3.1); the class hands blocks out zeroed, so the
 *  state word starts idle on every use. */
function rtProxyBlock(rt) {
  if (!rt.my.proxyAddr) {
    rt.my.proxyAddr = rtRegionAlloc(rt, PX_SIZE, 8);
  }
  return rt.my.proxyAddr;
}

/** A host function call, proxied to the coordinator (§5.7).
 *  The scalars of the signature are marshalled through this
 *  thread's proxy block; pointer arguments are plain addresses
 *  into the shared memory, which the coordinator's function
 *  dereferences itself — the call is the same call, executed
 *  in the context that holds the function. The thread blocks
 *  on the block's futex word (a bounded wait, re-checking, so
 *  no wakeup can be lost), servicing load tasks while parked
 *  per §5.3. Host call tasks are not serviced here: a host
 *  function that waits, through callExport, on the very
 *  thread that called it deadlocks — the caller's
 *  responsibility, as with main-thread proxying elsewhere. */
function rtHostProxyCall(rt, key, type, args) {
  if (type.params.length > PX_MAXARGS) {
    throw new Error(
      `tinyc: host function "${key}": ${type.params.length} parameters ` +
      `exceed the proxy limit of ${PX_MAXARGS}`);
  }
  if (type.results.length > 1) {
    throw new Error(
      `tinyc: host function "${key}": ${type.results.length} results ` +
      `exceed the proxy limit of 1`);
  }
  const codes = type.params.map((t) => PX_TYPE_CODES[t]);
  const resCode = type.results.length ? PX_TYPE_CODES[type.results[0]] : 0;
  if (codes.some((c) => !c) || (type.results.length && !resCode)) {
    throw new Error(
      `tinyc: host function "${key}": signature ` +
      `(${type.params.join(', ')}) -> (${type.results.join(', ')}) ` +
      `cannot cross the proxy`);
  }
  const keyBytes = rtEncoder.encode(key);
  if (keyBytes.length > PX_NAME_MAX) {
    throw new Error(`tinyc: host function "${key}": name too long to proxy`);
  }
  const base = rtProxyBlock(rt);
  const dv = new DataView(rt.memory.buffer);
  const m = new Uint8Array(rt.memory.buffer);
  const view = rt.view();
  const sidx = base / 4;
  if (Atomics.load(view, sidx) !== PX_IDLE) {
    throw new Error(
      `tinyc: host function "${key}": a proxy call is already ` +
      `outstanding on this thread`);
  }
  m.set(keyBytes, base + PX_NAME);
  dv.setInt32(base + PX_NAMELEN, keyBytes.length, true);
  dv.setInt32(base + PX_NARGS, args.length, true);
  dv.setInt32(base + PX_RESTYPE, resCode, true);
  for (let i = 0; i < args.length; i++) {
    m[base + PX_ARGTYPES + i] = codes[i];
    const at = base + PX_ARGS + i * 8;
    if (codes[i] === 1) dv.setInt32(at, args[i] | 0, true);
    else if (codes[i] === 2) dv.setBigInt64(at, BigInt(args[i]), true);
    else if (codes[i] === 3) dv.setFloat32(at, args[i], true);
    else dv.setFloat64(at, args[i], true);
  }
  const gen = (rt.readI32(base + PX_GEN) + 1) | 0;
  dv.setInt32(base + PX_GEN, gen, true);
  Atomics.store(view, sidx, PX_REQUEST);
  rt.port.postMessage({ type: 'host-call', slot: base, gen });
  const done = () =>
    Atomics.load(view, sidx) === PX_DONE &&
    rt.readI32(base + PX_GEN) === gen;
  while (!done()) {
    rtServiceLoads(rt);
    if (done()) break;
    const v = Atomics.load(view, sidx);
    if (v !== PX_DONE) Atomics.wait(view, sidx, v, POLL_MS);
  }
  const status = rt.readI32(base + PX_STATUS);
  let result;
  if (status === PX_ERROR) {
    const len = rt.readI32(base + PX_ERRLEN);
    const text = rtDecoder.decode(
      m.slice(base + PX_ERR, base + PX_ERR + len));
    Atomics.store(view, sidx, PX_IDLE);
    throw new Error(`tinyc: host function "${key}" failed: ${text}`);
  }
  if (resCode === 1) result = dv.getInt32(base + PX_RESULT, true);
  else if (resCode === 2) result = dv.getBigInt64(base + PX_RESULT, true);
  else if (resCode === 3) result = dv.getFloat32(base + PX_RESULT, true);
  else if (resCode === 4) result = dv.getFloat64(base + PX_RESULT, true);
  Atomics.store(view, sidx, PX_IDLE);
  return result;
}

/** This thread's net-request block, reserved on first use. */
function rtNetBlock(rt) {
  if (!rt.my.netAddr) rt.my.netAddr = rtRegionAlloc(rt, NET_SIZE, 8);
  return rt.my.netAddr;
}

/** Send one transport operation to the coordinator and wait
 *  for its result descriptor. The wait services load tasks,
 *  like a host-proxy wait: the coordinator may need this
 *  thread to build replicas before it can complete a request
 *  the operation depends on. Throws the coordinator's error
 *  text when the result reports failure. */
function rtNetCall(rt, op, desc) {
  const base = rtNetBlock(rt);
  const view = rt.view();
  const sidx = base / 4;
  if (Atomics.load(view, sidx) !== NET_IDLE) {
    throw new Error('tinyc: net: a net request is already outstanding on this thread');
  }
  const bytes = rtEncoder.encode(JSON.stringify(desc));
  const ptr = rt.shimEnv.env.malloc(bytes.length || 1);
  new Uint8Array(rt.memory.buffer).set(bytes, ptr);
  rt.writeI32(base + NET_OP, op);
  rt.writeI32(base + NET_DESC, ptr);
  rt.writeI32(base + NET_DESCLEN, bytes.length);
  Atomics.store(view, sidx, NET_REQUEST);
  rt.port.postMessage({ type: 'net-request', addr: base });
  while (Atomics.load(view, sidx) !== NET_DONE) {
    rtServiceLoads(rt);
    if (Atomics.load(view, sidx) === NET_DONE) break;
    const v = Atomics.load(view, sidx);
    if (v !== NET_DONE) Atomics.wait(view, sidx, v, POLL_MS);
  }
  const rptr = rt.readI32(base + NET_RESULT);
  const rlen = rt.readI32(base + NET_RESULTLEN);
  const text = rtDecoder.decode(
    new Uint8Array(rt.memory.buffer).slice(rptr, rptr + rlen));
  rt.shimEnv.env.free(rptr);
  rt.shimEnv.env.free(ptr);
  Atomics.store(view, sidx, NET_IDLE);
  const result = JSON.parse(text);
  if (!result.ok) throw new Error(result.error || 'tinyc: net: request failed');
  return result;
}

/** The stdio file backing for a thread worker. The process's
 *  file space lives with the coordinator — the transport
 *  state's arrangement, applied to files — so every operation
 *  crosses the net-request channel (op 9) and all threads of
 *  the process see the same files. A read pulls the content
 *  through the body-transfer channel (ops 6/7); a write pushes
 *  the whole content in shared-memory chunks under a write id
 *  and commits at writeEnd, the shim layer's write-through
 *  granularity. The closures run only during guest execution,
 *  when rt.shimEnv (the channel's allocator) exists. */
function workerFileSystem(rt) {
  const CHUNK = 64 * 1024;
  const scratch = (n) => rt.shimEnv.env.malloc(Math.max(1, Math.min(CHUNK, n)));
  return {
    read: (p) => {
      const r = rtNetCall(rt, 9, { fs: 'read', path: p });
      if (r.missing) return null;
      const out = new Uint8Array(r.bodyLen);
      try {
        if (r.bodyLen > 0) {
          const buf = scratch(r.bodyLen);
          try {
            for (let off = 0; off < r.bodyLen; off += CHUNK) {
              const len = Math.min(CHUNK, r.bodyLen - off);
              rtNetCall(rt, 6, { transfer: r.transfer, dest: buf, offset: off, len });
              out.set(new Uint8Array(rt.memory.buffer).slice(buf, buf + len), off);
            }
          } finally {
            rt.shimEnv.env.free(buf);
          }
        }
      } finally {
        rtNetCall(rt, 7, { transfer: r.transfer });
      }
      return out;
    },
    write: (p, bytes) => {
      const begin = rtNetCall(rt, 9, { fs: 'writeBegin', path: p });
      try {
        if (bytes.length > 0) {
          const buf = scratch(bytes.length);
          try {
            for (let off = 0; off < bytes.length; off += CHUNK) {
              const len = Math.min(CHUNK, bytes.length - off);
              new Uint8Array(rt.memory.buffer).set(
                bytes.subarray(off, off + len), buf);
              rtNetCall(rt, 9, {
                fs: 'writeChunk', writeId: begin.writeId, ptr: buf, len,
              });
            }
          } finally {
            rt.shimEnv.env.free(buf);
          }
        }
      } catch (err) {
        try { rtNetCall(rt, 9, { fs: 'writeAbort', writeId: begin.writeId }); }
        catch { /* the original error stands */ }
        throw err;
      }
      rtNetCall(rt, 9, { fs: 'writeEnd', writeId: begin.writeId });
    },
    remove: (p) => rtNetCall(rt, 9, { fs: 'remove', path: p }).removed,
    list: (p) => rtNetCall(rt, 9, { fs: 'list', path: p }).names,
  };
}

/** The ctx.net surface for a JS module replica in this worker:
 *  the same contract as the coordinator's, synchronous — each
 *  operation crosses to the coordinator through the net-request
 *  block and the calling thread waits. Bulk bytes move through
 *  the shared memory: wsSend's bytes are read from it by the
 *  coordinator; readBody's and wsRecv's bytes are written into
 *  it by the coordinator. */
function rtNetServices(rt) {
  return {
    isAsync: false,
    http: (desc) => {
      const r = rtNetCall(rt, 1, desc);
      return { status: r.status, headers: r.headers, bodyLen: r.bodyLen, transfer: r.transfer };
    },
    readBody: (transfer, dest, offset, len) => {
      rtNetCall(rt, 6, { transfer, dest, offset, len });
    },
    dropBody: (transfer) => { rtNetCall(rt, 7, { transfer }); },
    wsOpen: (url, protocols) => rtNetCall(rt, 2, { url, protocols }).conn,
    wsSend: (conn, ptr, len, binary) => {
      rtNetCall(rt, 3, { conn, ptr, len, binary: !!binary });
    },
    wsRecv: (conn, dest, capacity) => {
      const r = rtNetCall(rt, 4, { conn, dest, capacity });
      return { received: r.received, binary: r.binary, fin: r.fin, remaining: r.remaining };
    },
    wsClose: (conn) => { rtNetCall(rt, 5, { conn }); },
  };
}

/** The ctx a JS implementation runs against in this worker:
 *  the worker's shim context plus the process allocator (its
 *  state lives in the shared memory), callExport (a function
 *  export of any replica this thread holds, resolved through
 *  the worker's symbol table) and the synchronous net services.
 *  One ctx per replica record. */
function rtJsCtx(rt, wrec) {
  if (wrec.jsCtx) return wrec.jsCtx;
  const ctx = { ...rt.shimCtx };
  ctx.alloc = (n) => rt.shimEnv.env.malloc(n | 0);
  ctx.free = (p) => { rt.shimEnv.env.free(p | 0); };
  ctx.callExport = (name, ...args) => {
    const sym = rt.symbols.get(name);
    const target = sym && sym.wrec.instance
      ? sym.wrec.instance.exports[name] : undefined;
    if (typeof target !== 'function') {
      throw new Error(
        `tinyc: JS module "${wrec.canonical}": no function ` +
        `export named "${name}" to call`);
    }
    return target(...args);
  };
  ctx.callFunction = (ptr, ...args) => {
    const fn = rt.table.get(ptr | 0);
    if (typeof fn !== 'function') {
      throw new Error(
        `tinyc: JS module "${wrec.canonical}": no function ` +
        `at table index ${ptr} to call`);
    }
    return fn(...args);
  };
  ctx.net = rtNetServices(rt);
  wrec.jsCtx = ctx;
  return ctx;
}

/** Evaluate a replica's JS implementation in this worker and
 *  bind its declared JS exports: wrapped per the shim
 *  convention with their declared signatures and placed in
 *  this thread's table at the module's slots, so guest code
 *  calls them and takes their addresses like wasm functions.
 *  No Suspending wrap here: in a worker the implementation
 *  runs synchronously (its net operations block through the
 *  net-request channel), so an export declared async in the
 *  manifest returns plain values in this context. */
function rtBindJsPart(rt, wrec, wasmInstance) {
  const meta = wrec.meta;
  let raw;
  try {
    raw = rt.helpers.evaluateJsModule(meta.sourceText, wrec.canonical);
  } catch (err) {
    throw new Error(
      `tinyc: cannot load "${wrec.canonical}": its JS ` +
      `implementation failed to evaluate: ${err.message}`);
  }
  const ctx = rtJsCtx(rt, wrec);
  const out = {};
  for (const e of meta.exports) {
    if (e.origin !== 'js') continue;
    const fn = raw[e.name];
    if (typeof fn !== 'function') {
      throw new Error(
        `tinyc: cannot load "${wrec.canonical}": its JS ` +
        `implementation does not provide the declared export ` +
        `"${e.name}"`);
    }
    const bound = (...args) => fn(ctx, ...args);
    const wrapped = rt.helpers.makeWrapperFunction(bound, e.sig);
    rt.table.set(wrec.tableBase + e.value, wrapped);
    out[e.name] = wrapped;
  }
  return out;
}

/** The directory block covering `tid` (§6.6), or 0 when the
 *  tid is past the table's arithmetic cap. With `create`, a
 *  missing block is reserved, zeroed and published by CAS:
 *  the loser of a publication race discards its own block —
 *  a 32 KiB reservation the frontier never reclaims — and
 *  uses the winner's, so a reader that sees a block pointer
 *  always sees a zeroed block. */
function rtDirBlock(rt, tid, create) {
  const idx = tid >> 13;
  if (idx < 0 || idx >= DIR_BLOCKS) return 0;
  const view = rt.view();
  const at = rt.boot.dirAddr / 4 + idx;
  let block = Atomics.load(view, at);
  if (block || !create) return block;
  let fresh;
  try {
    fresh = rt.alloc.reserve(DIR_BLOCK_TIDS * 4, 4);
  } catch {
    return 0;
  }
  new Uint8Array(rt.memory.buffer).fill(0, fresh, fresh + DIR_BLOCK_TIDS * 4);
  const prev = Atomics.compareExchange(view, at, 0, fresh);
  return prev === 0 ? fresh : prev;
}

function rtDirGet(rt, tid) {
  const block = rtDirBlock(rt, tid, false);
  if (!block) return 0;
  return Atomics.load(rt.view(), block / 4 + (tid & (DIR_BLOCK_TIDS - 1)));
}

/** Register a thread's record before its id is handed out:
 *  ensure the block exists, then write the entry. A tid past
 *  the arithmetic cap is created unregistered, as before. */
function rtDirSet(rt, tid, recordAddr) {
  const block = rtDirBlock(rt, tid, true);
  if (!block) return;
  Atomics.store(rt.view(), block / 4 + (tid & (DIR_BLOCK_TIDS - 1)),
    recordAddr);
}

// -- the thread-region allocator (§3.1) --

function rtRegionLock(rt) {
  const view = rt.view();
  while (Atomics.compareExchange(view, ALLOC_LOCK_WORD / 4, 0, 1) !== 0) {
    // The lock is never held across a wait; contention is a
    // peer context mid-operation, so a plain spin is brief.
  }
}

function rtRegionUnlock(rt) {
  const view = rt.view();
  Atomics.store(view, ALLOC_LOCK_WORD / 4, 0);
  Atomics.notify(view, ALLOC_LOCK_WORD / 4, 1);
}

/** Find (or create) the class entry for (size, align); the
 *  caller holds the region lock. Returns its address, or 0
 *  when the class table is full. */
function rtRegionClass(rt, size, align, create) {
  const table = rt.boot.regionTableAddr;
  const dv = new DataView(rt.memory.buffer);
  const count = dv.getInt32(table, true);
  for (let i = 0; i < count; i++) {
    const at = table + 16 + i * 16;
    if (dv.getInt32(at, true) === size && dv.getInt32(at + 4, true) === align) {
      return at;
    }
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

/** Allocate a thread region of an exact size class. A hit on
 *  the class free list recycles a reaped thread's region; a
 *  miss carves fresh from the bump frontier (through the
 *  shim allocator, after the region lock is released — that
 *  allocator takes the same lock word itself). */
function rtRegionAlloc(rt, size, align) {
  align = align || 4;
  let addr = 0;
  rtRegionLock(rt);
  try {
    const cls = rtRegionClass(rt, size, align, true);
    if (cls) {
      const head = rt.readI32(cls + 8);
      if (head) {
        addr = head;
        rt.writeI32(cls + 8, rt.readI32(head));
      }
    }
  } finally {
    rtRegionUnlock(rt);
  }
  if (!addr) return rt.alloc.reserve(size, align);
  if (size <= REGION_ZERO_MAX) {
    new Uint8Array(rt.memory.buffer).fill(0, addr, addr + size);
  }
  return addr;
}

/** Return a thread region to its class free list. */
function rtRegionFree(rt, addr, size, align) {
  if (!addr) return;
  align = align || 4;
  rtRegionLock(rt);
  try {
    const cls = rtRegionClass(rt, size, align, true);
    if (cls) {
      rt.writeI32(addr, rt.readI32(cls + 8));
      rt.writeI32(cls + 8, addr);
    }
  } finally {
    rtRegionUnlock(rt);
  }
}

/** Instantiate one replica from its boot/task description and
 *  register its exports in the worker's symbol table (first
 *  wins; that table serves the JS parts' callExport — replica
 *  import resolution proper is rtResolveFunction's, which
 *  follows the coordinator's per-importer order). */
function rtAddReplica(rt, m) {
  // manifestToLibrary returns the library object; the layout
  // fields live on its .meta.
  const meta = rt.helpers.manifestToLibrary(m.manifest, m.canonical).meta;
  const wrec = {
    canonical: m.canonical,
    memoryBase: m.memoryBase,
    tableBase: m.tableBase,
    handle: m.handle,
    global: Boolean(m.global),
    meta,
    manifest: m.manifest,
    bodyBytes: m.bodyBytes,
    // Needed entries arrive as the coordinator's resolved
    // canonical paths (both senders — boot data and load
    // tasks — resolve the recorded names through the
    // declaring module's manifest search_dirs before
    // sending); canonicalizing them here is a normalization
    // no-op for absolute paths, kept so visibility checks
    // against replica records compare like with like. The
    // meta.needed fallback (raw recorded names, resolved
    // against this module's own directory) covers a sender
    // that still passes spellings.
    needed: (m.needed ?? meta.needed ?? []).map((n) =>
      rt.helpers.canonicalModulePath(n,
        m.canonical.slice(0, m.canonical.lastIndexOf('/')) || '/')),
    exports: new Map(m.exports.map(([n, e]) => [n, e])),
    instance: null,
    tlsBaseGlobal: null,
    importTypes: null,
  };
  // A js-kind replica evaluates the unit's implementation in
  // this worker (the code is per-context; the data is the
  // shared memory, as with a wasm replica). A mixed replica
  // instantiates its wasm body first, then binds the JS part
  // against the merged record.
  let instance = null;
  if (meta.kind !== 'js') {
    const compiled = new WebAssembly.Module(m.bodyBytes);
    wrec.importTypes = rt.helpers.parseImportTypes(m.bodyBytes);
    instance = new WebAssembly.Instance(
      compiled, rtReplicaImports(rt, wrec, compiled));
    wrec.instance = instance;
  } else {
    wrec.importTypes = new Map();
  }
  if (meta.kind !== 'wasm') {
    const jsExports = rtBindJsPart(rt, wrec, instance);
    wrec.instance = instance
      ? { exports: { ...instance.exports, ...jsExports } }
      : { exports: {
          ...jsExports,
          __tinyc_dylink_init: () => 0,
          __tinyc_dylink_fini: () => {},
        } };
  }
  rt.records.set(wrec.canonical, wrec);
  rt.byHandle.set(wrec.handle, wrec);
  // Register by unit file name, first loaded wins (the
  // coordinator's _registerModuleName rule): a dlopen by name
  // finds a replica wherever the coordinator placed it — the
  // worker never resolves a name to a path itself.
  const base = wrec.canonical.slice(wrec.canonical.lastIndexOf('/') + 1);
  if (!rt.byName.has(base)) rt.byName.set(base, wrec);
  for (const [name, e] of wrec.exports) {
    if (!rt.symbols.has(name)) rt.symbols.set(name, { wrec, entry: e });
  }
  return wrec;
}

/** This thread's regions for a module, allocated on the later
 *  of thread creation and module arrival (§3.1, §7.2). The
 *  main thread's stack is the module's embedded span (region
 *  base null); its TLS area is allocated like any thread's. */
function rtEnsureRegions(rt, wrec) {
  let region = rt.my.regions[wrec.canonical];
  if (!region) {
    region = { stackBase: null, tlsArea: 0 };
    rt.my.regions[wrec.canonical] = region;
    if (rt.my.id !== 1 && wrec.meta.stackSize !== undefined) {
      region.stackBase = rtRegionAlloc(rt, wrec.meta.stackSize, 16);
    }
  }
  if (wrec.meta.tlsSize > 0 && !region.tlsArea) {
    region.tlsArea = rtTlsAlloc(rt, wrec);
  }
  return region;
}

function rtTlsAlloc(rt, wrec) {
  const addr = rtRegionAlloc(rt, wrec.meta.tlsSize, wrec.meta.tlsAlign || 4);
  const m = new Uint8Array(rt.memory.buffer);
  m.fill(0, addr, addr + wrec.meta.tlsSize);
  if (wrec.meta.tlsTemplate) m.set(wrec.meta.tlsTemplate, addr);
  return addr;
}

function rtTlsArea(rt, wrec) {
  const region = rtEnsureRegions(rt, wrec);
  return region.tlsArea;
}

/** Point a replica's per-thread state at this thread: the
 *  stack pointer (through the swap export) and the TLS base. */
function rtInstallThreadState(rt, wrec) {
  const region = rtEnsureRegions(rt, wrec);
  if (wrec.meta.stackSize !== undefined && region.stackBase !== null) {
    wrec.instance.exports.__tinyc_dylink_swap_sp(
      region.stackBase + wrec.meta.stackSize);
  }
  if (wrec.tlsBaseGlobal) {
    wrec.tlsBaseGlobal.value = region.tlsArea;
  }
}

/** Run a replica's init on this thread's context. Only the
 *  primary context for a load calls this (§5.4). */
function rtRunInit(rt, wrec) {
  rtInstallThreadState(rt, wrec);
  const rc = wrec.instance.exports.__tinyc_dylink_init(wrec.handle);
  if (rc !== 0) {
    throw new Error(
      `tinyc: initialization of "${wrec.canonical}" failed: ` +
      `its DllMain returned FALSE`);
  }
}

/** The main worker's entry dispatch, mirroring the
 *  single-context runMainModule's shapes. */
function rtRunMainEntry(rt, main, runOptions) {
  const ex = main.instance.exports;
  if (runOptions.entry) {
    const fn = ex[runOptions.entry];
    if (typeof fn !== 'function') {
      throw new Error(`tinyc: entry point "${runOptions.entry}" not found`);
    }
    return fn(...(runOptions.callArgs ?? []));
  }
  if (typeof ex._start === 'function') {
    ex._start();
    return { exitCode: 0 };
  }
  if (typeof ex.main === 'function') {
    const args = rt.boot.args;
    const enc = rtEncoder;
    const ptrs = [];
    let size = 0;
    for (const a of args) { const n = enc.encode(a).length + 1; ptrs.push(n); size += n; }
    const argv = rt.alloc.reserve(size + (args.length + 1) * 4, 16);
    const m = new Uint8Array(rt.memory.buffer);
    const dv = new DataView(rt.memory.buffer);
    let at = argv + (args.length + 1) * 4;
    args.forEach((a, i) => {
      dv.setInt32(argv + i * 4, at, true);
      const b = enc.encode(a);
      m.set(b, at);
      m[at + b.length] = 0;
      at += b.length + 1;
    });
    dv.setInt32(argv + args.length * 4, 0, true);
    const rc = ex.main(args.length, argv);
    return { exitCode: rc | 0 };
  }
  throw new Error('tinyc: the main module exports no entry point');
}

/** Resolve a function name for an importing replica, in the
 *  coordinator's order (its _buildImports): the global scope
 *  first — replicas the coordinator marked global, in the
 *  order they were added here, first exporter wins, as in its
 *  _globalSymbols table — then the importer's visibility
 *  closure: its needed edges walked depth-first in listed
 *  order, transitively, the importer itself excluded (its
 *  _lookupClosure). Last, a mixed unit's own JS-part export:
 *  its wasm body's import of its own JS half. Returns
 *  { wrec, entry } or null.
 *
 *  This is deliberately not the flat rt.symbols table: that
 *  table registers every replica's exports first-wins in the
 *  order replicas are added, which is load-completion order —
 *  a unit's dependencies are added before the unit itself.
 *  When two sibling units export the same name, completion
 *  order and the importer's needed order can name different
 *  winners (libpqc depends on libmbedtls, so libmbedtls is
 *  added first and would win the flat table, while a guest
 *  linking -lpqc before -lmbedcrypto is bound to libpqc by
 *  the coordinator's closure walk). The closure walk is also
 *  the visibility rule: a provider outside it does not bind,
 *  even when it is the flat table's holder. */
function rtResolveFunction(rt, importer, name) {
  for (const cand of rt.records.values()) {
    if (!cand.global) continue;
    const e = cand.exports.get(name);
    if (e && e.kind === 0) return { wrec: cand, entry: e };
  }
  const seen = new Set([importer.canonical]);
  const stack = [];
  const pushDeps = (rec) => {
    const deps = rec.needed ?? [];
    for (let i = deps.length - 1; i >= 0; i--) stack.push(deps[i]);
  };
  pushDeps(importer);
  while (stack.length > 0) {
    const canonical = stack.pop();
    if (seen.has(canonical)) continue;
    seen.add(canonical);
    const cand = rt.records.get(canonical);
    if (!cand) continue;
    const e = cand.exports.get(name);
    if (e && e.kind === 0) return { wrec: cand, entry: e };
    pushDeps(cand);
  }
  if (importer.meta.exports.some(
    (e) => e.name === name && e.kind === 0 && e.origin === 'js')) {
    const e = importer.exports.get(name);
    if (e && e.kind === 0) return { wrec: importer, entry: e };
  }
  return null;
}

/** Assemble a replica's imports from this worker's universe:
 *  its shim set first, then the coordinator-ordered resolution
 *  of rtResolveFunction, then a stub that names the missing
 *  function if it is ever called. */
function rtReplicaImports(rt, wrec, compiled) {
  const imports = {};
  const add = (mod, name, value) => { (imports[mod] ??= {})[name] = value; };
  for (const imp of WebAssembly.Module.imports(compiled)) {
    if (imp.module === 'env' && imp.name === 'memory') {
      add('env', 'memory', rt.memory); continue;
    }
    if (imp.module === 'env' && imp.name === '__indirect_function_table') {
      add('env', '__indirect_function_table', rt.table); continue;
    }
    if (imp.module === 'env' && imp.name === '__memory_base') {
      add('env', '__memory_base',
        new WebAssembly.Global({ value: 'i32' }, wrec.memoryBase)); continue;
    }
    if (imp.module === 'env' && imp.name === '__table_base') {
      add('env', '__table_base',
        new WebAssembly.Global({ value: 'i32' }, wrec.tableBase)); continue;
    }
    if (imp.module === 'env' && imp.name === '__tls_base') {
      const g = new WebAssembly.Global({ value: 'i32', mutable: true }, 0);
      wrec.tlsBaseGlobal = g;
      add('env', '__tls_base', g); continue;
    }
    if (imp.module === 'GOT.func' || imp.module === 'GOT.mem' ||
        imp.module === 'GOT.tls') {
      const kind = imp.module === 'GOT.func' ? 'func'
        : imp.module === 'GOT.mem' ? 'mem' : 'tls';
      add(imp.module, imp.name, rtGotEntry(rt, kind, imp.name).global);
      continue;
    }
    if (imp.kind === 'function') {
      add(imp.module, imp.name, rtFunctionImport(rt, wrec, imp));
      continue;
    }
    if (imp.kind === 'global') {
      add(imp.module, imp.name,
        new WebAssembly.Global({ value: imp.type.value },
          imp.type.value === 'i64' ? 0n : 0));
      continue;
    }
    if (imp.kind === 'memory') { add(imp.module, imp.name, rt.memory); continue; }
    if (imp.kind === 'table') { add(imp.module, imp.name, rt.table); continue; }
    throw new Error(
      `tinyc: unsupported import kind "${imp.kind}" for ` +
      `"${imp.module}.${imp.name}" in a thread worker`);
  }
  return imports;
}

function rtFunctionImport(rt, wrec, imp) {
  const type = wrec.importTypes.get(`${imp.module}.${imp.name}`) ?? RT_DEFAULT_TYPE;
  if (rt.hostImports.has(`${imp.module}.${imp.name}`)) {
    // A host-supplied function: it shadows any same-named
    // package shim exactly as on the coordinator, and is
    // reached through the §5.7 proxy.
    const key = `${imp.module}.${imp.name}`;
    return rt.helpers.makeWrapperFunction(
      (...args) => rtHostProxyCall(rt, key, type, args), type);
  }
  const shimLayer = rt.shimEnv[imp.module];
  const raw = shimLayer ? shimLayer[imp.name] : undefined;
  if (raw !== undefined) {
    return typeof raw === 'function'
      ? rt.helpers.makeWrapperFunction(raw, type) : raw;
  }
  const hit = rtResolveFunction(rt, wrec, imp.name);
  if (hit) {
    if (hit.wrec.instance) {
      const target = hit.wrec.instance.exports[imp.name];
      if (typeof target === 'function') return target;
    }
    // The defining replica is not instantiated yet (it is
    // built after this one in boot order, or it is this very
    // module, whose merged instance exists only once its JS
    // part is bound): resolve the target at call time, when
    // every replica of the process exists.
    const name = imp.name;
    const owner = hit.wrec;
    return rt.helpers.makeWrapperFunction((...args) => {
      const target = owner.instance && owner.instance.exports[name];
      if (typeof target !== 'function') {
        throw new Error(`tinyc: call to unresolved function "${name}"`);
      }
      return target(...args);
    }, type);
  }
  const name = imp.name;
  // No provider is registered yet: the provider may be a
  // replica built later in boot order (the main module, added
  // last, is the usual case). Re-resolve at call time with
  // the same coordinator order, when every replica of the
  // process exists; a name that is still unprovided then
  // fails as unresolved, as on the coordinator.
  return rt.helpers.makeWrapperFunction((...args) => {
    const h = rtResolveFunction(rt, wrec, name);
    const target = h && h.wrec.instance
      ? h.wrec.instance.exports[name] : undefined;
    if (typeof target !== 'function') {
      throw new Error(`tinyc: call to unresolved function "${name}"`);
    }
    return target(...args);
  }, type);
}

// -- the §5.3 wait loop and §5.4 task service --

/** Bounded poll: service pending coordinator work, then wait
 *  briefly on the control block's load word (any load or call
 *  activity notifies it), until `cond` holds. */
function rtWaitLoop(rt, cond) {
  const view = rt.view();
  const idx = rt.boot.controlAddr / 4;
  while (!cond()) {
    rtServicePending(rt);
    if (cond()) break;
    const v = Atomics.load(view, idx);
    Atomics.wait(view, idx, v, POLL_MS);
  }
}

/** One bounded step of the same loop, for timed waits that
 *  compose their own condition. Returns cond()'s value. */
function rtWaitStep(rt, cond) {
  rtServicePending(rt);
  if (cond()) return true;
  const view = rt.view();
  const idx = rt.boot.controlAddr / 4;
  const v = Atomics.load(view, idx);
  Atomics.wait(view, idx, v, POLL_MS);
  return cond();
}

function rtServicePending(rt) {
  rtServiceLoads(rt);
  if (rt.my.id === 1) {
    const cb = rt.boot.controlAddr;
    const cseq = rt.readI32(cb + CB_CALL_SEQ);
    if (cseq > rt.lastCallSeq) {
      rt.lastCallSeq = cseq;
      rtServiceCall(rt, rt.readI32(cb + CB_CALL_TASK_ADDR));
    }
  }
}

/** The load half of the pending work: apply any load task the
 *  coordinator has posted. The §5.7 proxy wait services loads
 *  through this alone — a host call task (§5.5) is guest code
 *  on this thread's stacks, and running it while the thread is
 *  parked inside a host function would invert the call. */
function rtServiceLoads(rt) {
  const cb = rt.boot.controlAddr;
  const seq = rt.readI32(cb + CB_LOAD_SEQ);
  if (seq > rt.lastTaskSeq) {
    const payloadAddr = rt.readI32(cb + CB_TASK_ADDR);
    if (rt.readI32(cb + CB_LOAD_FAILED) === seq) {
      const requester = rt.readI32(payloadAddr + 8);
      const errLen = rt.readI32(payloadAddr + 40);
      const errBytes = new Uint8Array(rt.memory.buffer)
        .subarray(payloadAddr + 44, payloadAddr + 44 + errLen);
      rt.lastTask = {
        seq, requester, handle: 0, failed: true,
        error: rtDecoder.decode(errBytes.slice()),
      };
      rt.lastTaskSeq = seq;
    } else {
      rtApplyLoadTask(rt, payloadAddr);
    }
  }
}

/** Apply one load task: replicas, GOT fills, table slots and
 *  this thread's regions for the new modules; then ack. If
 *  this worker is the §5.4 requester, it also runs the inits
 *  once every context has acked, publishes the baked stack
 *  tops, and sets the load-done word. */
function rtApplyLoadTask(rt, payloadAddr) {
  const dv = new DataView(rt.memory.buffer);
  const m = new Uint8Array(rt.memory.buffer);
  let p = payloadAddr;
  const rd = () => { const v = dv.getInt32(p, true); p += 4; return v; };
  const rstr = () => {
    const len = rd();
    const s = rtDecoder.decode(m.slice(p, p + len));
    p += len + ((4 - (len % 4)) % 4);
    return s;
  };
  const seq = rd();
  const initBy = rd();
  const requester = rd();
  const handle = rd();
  const moduleCount = rd();
  const tableFree = rd();
  const gotCount = rd();
  const slotCount = rd();
  rd(); // reserved
  rd(); // baked-tops block address (filled by whoever inits)
  rd(); // error text length (the error text itself sits here,
        // after the header, when the load has failed)
  const gots = [];
  for (let i = 0; i < gotCount; i++) {
    const kindWord = rd();
    const name = rstr();
    const value = rd();
    const definer = rstr();
    const offset = rd();
    gots.push({
      kind: kindWord === 0 ? 'func' : kindWord === 1 ? 'mem' : 'tls',
      name, value, definer, offset,
    });
  }
  const slotDescs = [];
  for (let i = 0; i < slotCount; i++) {
    const slot = rd();
    const kindWord = rd();
    const name = rstr();
    const params = rstr();
    const results = rstr();
    slotDescs.push({
      slot, name,
      kind: kindWord === 0 ? 'stub' : kindWord === 1 ? 'shim' : 'host',
      params: params ? params.split(',') : [],
      results: results ? results.split(',') : [],
    });
  }
  const mods = [];
  for (let i = 0; i < moduleCount; i++) {
    const canonical = rstr();
    const memoryBase = rd();
    const tableBase = rd();
    const modHandle = rd();
    const global = rd();
    const manifestLen = rd();
    const manifest = JSON.parse(
      rtDecoder.decode(m.slice(p, p + manifestLen)));
    p += manifestLen + ((4 - (manifestLen % 4)) % 4);
    const bodyLen = rd();
    const bodyBytes = m.slice(p, p + bodyLen);
    p += bodyLen + ((4 - (bodyLen % 4)) % 4);
    // The needed edges arrive as the coordinator's resolved
    // canonical paths, written after the body (see the
    // coordinator's load-task writer); the manifest's recorded
    // names are not consulted here.
    const neededCount = rd();
    const needed = [];
    for (let i = 0; i < neededCount; i++) needed.push(rstr());
    mods.push({
      canonical, memoryBase, tableBase, handle: modHandle,
      global, manifest, bodyBytes,
      exports: (Array.isArray(manifest.exports) ? manifest.exports : [])
        .map((e) => [String(e.name), {
          kind: e.kind | 0, value: e.value | 0, tls: e.tls ? 1 : 0,
        }]),
      needed,
    });
  }
  const hostCount = rd();
  for (let i = 0; i < hostCount; i++) rt.hostImports.add(rstr());
  rt.lastTask = { seq, requester, handle, failed: false, error: '' };
  for (const g of gots) rtApplyGot(rt, g);
  for (const d of slotDescs) {
    if (!rt.slotDesc.has(d.slot)) rtBuildSlot(rt, d);
  }
  const newWrecs = [];
  for (const mod of mods) {
    if (!rt.records.has(mod.canonical)) newWrecs.push(rtAddReplica(rt, mod));
  }
  for (const wrec of newWrecs) {
    rtEnsureRegions(rt, wrec);
    if (rt.my.id !== 1) rtInstallThreadState(rt, wrec);
  }
  rtRefreshGotTls(rt);
  // Acknowledge: this context now holds its replicas.
  if (rt.my.recordAddr) {
    const view = rt.view();
    Atomics.store(view, (rt.my.recordAddr + TR_ACK) / 4, seq);
    Atomics.notify(view, (rt.my.recordAddr + TR_ACK) / 4);
  }
  rt.lastTaskSeq = seq;
  if (initBy === 1 && requester === rt.my.id) {
    // Wait for every context's ack, then run the inits here.
    const cb = rt.boot.controlAddr;
    rtWaitLoop(rt, () => rt.readI32(cb + CB_ACKS_DONE) >= seq);
    try {
      const topsAddr = rt.alloc.reserve(mods.length * 4, 4);
      mods.forEach((mod, i) => {
        const wrec = rt.records.get(mod.canonical);
        rtRunInit(rt, wrec);
        let baked = 0;
        const swap = wrec.instance.exports.__tinyc_dylink_swap_sp;
        if (typeof swap === 'function') {
          baked = swap(0);
          // The requester's own stack for the new module is
          // its region (the main thread keeps the baked span).
          if (rt.my.id !== 1) {
            const region = rtEnsureRegions(rt, wrec);
            swap(region.stackBase + wrec.meta.stackSize);
          } else {
            swap(baked);
          }
        }
        rt.writeI32(topsAddr + i * 4, baked);
      });
      rt.writeI32(payloadAddr + 36, topsAddr);
      const view = rt.view();
      Atomics.store(view, (cb + CB_LOAD_DONE) / 4, seq);
      Atomics.notify(view, (cb + CB_LOAD_DONE) / 4);
    } catch (err) {
      const bytes = rtEncoder.encode(
        err && err.message ? err.message : String(err));
      const m2 = new Uint8Array(rt.memory.buffer);
      rt.writeI32(payloadAddr + 40, bytes.length);
      m2.set(bytes, payloadAddr + 44);
      const view = rt.view();
      Atomics.store(view, (rt.boot.controlAddr + CB_LOAD_FAILED) / 4, seq);
      Atomics.notify(view, (rt.boot.controlAddr + CB_LOAD_FAILED) / 4);
      rt.lastTask.failed = true;
      rt.lastTask.error = rtDecoder.decode(bytes.slice());
    }
  } else if (rt.my.id === 1) {
    // The main replica adopts each new module's baked stack
    // top once the load completes (§3.1); until then its stack
    // pointer for the module stays unset and nothing may call
    // in — the handle only escapes once the load completes.
    rt.pendingMainSp.push({ seq, payloadAddr, mods });
  }
  rtAdoptPendingMainSp(rt);
}

function rtAdoptPendingMainSp(rt) {
  if (rt.my.id !== 1 || rt.pendingMainSp.length === 0) return;
  const cb = rt.boot.controlAddr;
  const done = rt.readI32(cb + CB_LOAD_DONE);
  rt.pendingMainSp = rt.pendingMainSp.filter((task) => {
    if (done < task.seq) return true;
    const topsAddr = rt.readI32(task.payloadAddr + 36);
    task.mods.forEach((mod, i) => {
      const wrec = rt.records.get(mod.canonical);
      if (!wrec || !topsAddr) return;
      const swap = wrec.instance.exports.__tinyc_dylink_swap_sp;
      if (typeof swap === 'function') {
        swap(rt.readI32(topsAddr + i * 4));
      }
    });
    return false;
  });
}

/** A host callExport delegated to the main thread's worker
 *  (§5.5): run it on this context and report by message. */
function rtServiceCall(rt, payloadAddr) {
  const dv = new DataView(rt.memory.buffer);
  const m = new Uint8Array(rt.memory.buffer);
  let p = payloadAddr;
  const rd = () => { const v = dv.getInt32(p, true); p += 4; return v; };
  const rstr = () => {
    const len = rd();
    const s = rtDecoder.decode(m.slice(p, p + len));
    p += len + ((4 - (len % 4)) % 4);
    return s;
  };
  const seq = rd();
  rd(); // result word (unused; the reply travels by message)
  const canonical = rstr();
  const name = rstr();
  const argc = rd();
  const args = [];
  for (let i = 0; i < argc; i++) args.push(rd());
  const wrec = rt.records.get(canonical);
  try {
    const fn = wrec && wrec.instance.exports[name];
    if (typeof fn !== 'function') {
      throw new Error(`tinyc: export "${name}" not found in "${canonical}"`);
    }
    const value = fn(...args);
    rt.port.postMessage({ type: 'call-done', seq, ok: true, value });
  } catch (err) {
    if (isExitSignal(err)) {
      rt.port.postMessage({ type: 'process-exit', code: err.exitCode | 0 });
      self.close();
      return;
    }
    if (err instanceof ThreadExitSignal) {
      rtThreadExit(rt, err.value);
      return;
    }
    rt.port.postMessage({
      type: 'call-done', seq, ok: false,
      message: err && err.message ? err.message : String(err),
    });
  }
}

// -- thread exit (§6.6) --

function rtRunKeyDestructors(rt) {
  const keyTable = rt.boot.keyTableAddr;
  if (!rt.my.keyArrayAddr) return;
  const view = rt.view();
  for (let pass = 0; pass < PTHREAD_DESTRUCTOR_ITERATIONS; pass++) {
    let called = false;
    for (let k = 0; k < PTHREAD_KEYS_MAX; k++) {
      const value = rt.readI32(rt.my.keyArrayAddr + k * 4);
      if (value === 0) continue;
      const dtor = Atomics.load(view, (keyTable + k * 4) / 4);
      if (!dtor) continue;
      rt.writeI32(rt.my.keyArrayAddr + k * 4, 0);
      const fn = rt.table.get(dtor);
      if (typeof fn === 'function') { fn(value); called = true; }
    }
    if (!called) break;
  }
}

function rtThreadExit(rt, value) {
  try { rtRunKeyDestructors(rt); } catch { /* exit proceeds */ }
  if (rt.my.id !== 1) {
    // Return this thread's regions to their size classes
    // (§3.1) before the exit becomes observable in the
    // record: a joiner reads only the record, and the record
    // alone outlives the thread — the coordinator reaps it
    // once a join has taken the exit value, or at a detached
    // thread's exit. The main thread's regions are not
    // returned; the process ends with it (§2.3).
    for (const wrec of rt.records.values()) {
      const region = rt.my.regions[wrec.canonical];
      if (!region) continue;
      if (region.stackBase) {
        rtRegionFree(rt, region.stackBase, wrec.meta.stackSize, 16);
        region.stackBase = null;
      }
      if (region.tlsArea) {
        rtRegionFree(rt, region.tlsArea, wrec.meta.tlsSize,
          wrec.meta.tlsAlign || 4);
        region.tlsArea = 0;
      }
    }
    if (rt.my.keyArrayAddr) {
      rtRegionFree(rt, rt.my.keyArrayAddr, PTHREAD_KEYS_MAX * 4, 4);
      rt.my.keyArrayAddr = 0;
    }
    if (rt.my.proxyAddr) {
      rtRegionFree(rt, rt.my.proxyAddr, PX_SIZE, 8);
      rt.my.proxyAddr = 0;
    }
  }
  if (rt.my.recordAddr) {
    const view = rt.view();
    Atomics.store(view, (rt.my.recordAddr + TR_EXIT) / 4, value | 0);
    Atomics.store(view, (rt.my.recordAddr + TR_STATE) / 4, 1);
    Atomics.notify(view, (rt.my.recordAddr + TR_STATE) / 4);
  }
  rt.port.postMessage(
    { type: 'thread-exit', threadId: rt.my.id, exitValue: value | 0 });
  self.close();
}

// -- the real tier's pthread set (§6 over shared words) --

function createRealPthreadShims(rt) {
  const view = () => rt.view();
  const load = (addr) => Atomics.load(view(), addr / 4);
  const store = (addr, v) => Atomics.store(view(), addr / 4, v | 0);
  const cas = (addr, expect, repl) =>
    Atomics.compareExchange(view(), addr / 4, expect, repl);

  function keyArray() {
    if (!rt.my.keyArrayAddr) {
      rt.my.keyArrayAddr = rtRegionAlloc(rt, PTHREAD_KEYS_MAX * 4, 4);
    }
    return rt.my.keyArrayAddr;
  }

  // The mutex algorithm of §6.3, over shared words with the
  // §5.3 wait loop. Returns 0 or an error code; a deadline, when
  // given, is a Date.now() millisecond instant.
  function mutexLockLoop(addr, deadline) {
    const kind = load(addr + 12);
    if (kind === -1) return EINVAL;
    for (;;) {
      rtServicePending(rt);
      const state = load(addr);
      if (state === 0) {
        if (cas(addr, 0, 1) === 0) {
          store(addr + 4, rt.my.id);
          store(addr + 8, 1);
          return 0;
        }
        continue;
      }
      if (load(addr + 4) === rt.my.id) {
        if (kind === 2) {
          const count = load(addr + 8) + 1;
          if (count <= 0) return EDEADLK;
          store(addr + 8, count);
          return 0;
        }
        if (kind === 1) return EDEADLK;
        // Normal mutex, self-held: POSIX leaves this undefined;
        // the wait below never completes (the real tier makes
        // no deadlock promise, §12).
      } else if (state === 1) {
        // Mark contention with a CAS: a blind store could
        // stamp 2 onto a mutex the owner has just released,
        // stranding it ownerless with nobody left to notify.
        cas(addr, 1, 2);
      }
      if (deadline !== null && Date.now() >= deadline) return ETIMEDOUT;
      const v = load(addr);
      Atomics.wait(view(), addr / 4, v, POLL_MS);
    }
  }

  function mutexRelease(addr) {
    // Clear owner and count while the state still reads
    // held, then CAS the state itself to 0 — retrying across
    // a waiter's 1 -> 2 contention mark — so no interleaving
    // can erase a fresh claim or strand the mutex at 2 with
    // no owner.
    store(addr + 8, 0);
    store(addr + 4, 0);
    let prev = load(addr);
    for (;;) {
      const got = cas(addr, prev, 0);
      if (got === prev) break;
      prev = got;
    }
    if (prev === 2) Atomics.notify(view(), addr / 4, 1);
  }

  function mutexUnlockImpl(addr) {
    const kind = load(addr + 12);
    if (kind === -1) return EINVAL;
    if (load(addr) === 0) return EINVAL;
    if (load(addr + 4) !== rt.my.id) return EPERM;
    if (kind === 2) {
      const count = load(addr + 8) - 1;
      if (count > 0) { store(addr + 8, count); return 0; }
    }
    mutexRelease(addr);
    return 0;
  }

  function condWaitImpl(condAddr, mutexAddr, deadline) {
    const mtxKind = load(mutexAddr + 12);
    const savedCount = mtxKind === 2 ? load(mutexAddr + 8) : 1;
    const seq0 = load(condAddr);
    Atomics.add(view(), (condAddr + 4) / 4, 1);
    // Release the mutex whole, as one step (§6.4).
    mutexRelease(mutexAddr);
    let timedOut = false;
    for (;;) {
      if (load(condAddr) !== seq0) break;
      if (deadline !== null && Date.now() >= deadline) {
        timedOut = load(condAddr) === seq0;
        break;
      }
      if (rtWaitStep(rt, () => load(condAddr) !== seq0)) break;
    }
    Atomics.sub(view(), (condAddr + 4) / 4, 1);
    const rc = mutexLockLoop(mutexAddr, null);
    if (rc !== 0) return rc;
    if (mtxKind === 2) store(mutexAddr + 8, savedCount);
    return timedOut ? ETIMEDOUT : 0;
  }

  // -- semaphores, read-write locks, barriers (§6.7-§6.9) --
  // The same object layouts and policies as the simulated
  // tier, over shared words: the value/state word of each
  // object is its wait word, woken with a bounded poll like
  // every other wait in this tier (§5.3).
  const SEM_VALUE_MAX = 2147483647;

  // The semaphore API records failures in the guest's errno
  // cell, not in a return code; the state object is the one
  // this worker's default shim set owns (startThreadWorker
  // wires the same object into both).
  function semFail(code) {
    const st = rt.errnoState;
    if (st) {
      st.value = code;
      if (st.cell) rt.writeI32(st.cell, code);
    }
    return -1;
  }

  // The scheduling surface (§6.10), over this worker's words
  // and its own errno state, like the semaphores above.
  const schedShims = createSchedShims({
    fail: semFail,
    readI32: load,
    writeI32: store,
    bytes: () => new Uint8Array(rt.memory.buffer),
  });

  function semWaitLoop(s, deadline) {
    for (;;) {
      rtServicePending(rt);
      if (load(s + 12) === -1) return semFail(EINVAL);
      const v = load(s);
      if (v > 0) {
        if (cas(s, v, v - 1) === v) return 0;
        continue;
      }
      if (deadline !== null && Date.now() >= deadline) {
        return semFail(ETIMEDOUT);
      }
      // Register as a waiter before sleeping so sem_destroy
      // can see the wait; the sleep is on the value word with
      // the value just observed, so a post that lands first
      // either wakes the wait or makes it return at once.
      Atomics.add(view(), (s + 4) / 4, 1);
      if (load(s) === 0 && load(s + 12) !== -1) {
        Atomics.wait(view(), s / 4, 0, POLL_MS);
      }
      Atomics.sub(view(), (s + 4) / 4, 1);
    }
  }

  function rwTryAcquire(rw, write) {
    if (load(rw + 12) === -1) return EINVAL;
    const state = load(rw);
    if (write) {
      if (state === -1 && load(rw + 4) === rt.my.id) return EDEADLK;
      if (state !== 0) return null;
      if (cas(rw, 0, -1) !== 0) return null;
      store(rw + 4, rt.my.id);
      return 0;
    }
    if (state === -1) {
      // The write holder's own read folds into its write
      // hold, as in the simulated tier.
      return load(rw + 4) === rt.my.id ? 0 : null;
    }
    return cas(rw, state, state + 1) === state ? 0 : null;
  }

  function rwLockLoop(rw, write, deadline) {
    for (;;) {
      rtServicePending(rt);
      const got = rwTryAcquire(rw, write);
      if (got !== null) return got;
      if (deadline !== null && Date.now() >= deadline) return ETIMEDOUT;
      Atomics.add(view(), (rw + 8) / 4, 1);
      const v = load(rw);
      Atomics.wait(view(), rw / 4, v, POLL_MS);
      Atomics.sub(view(), (rw + 8) / 4, 1);
    }
  }

  // -- the named-semaphore registry (§6.7) --
  // The same table layout as the simulated tier keeps, at the
  // address in the reserved header word HDR_SEM_REGISTRY.
  // Registry operations never block, so the spin word at the
  // table's head is only ever held for a few memory accesses;
  // the bounded pause keeps a descheduled holder from
  // stranding the spinners.
  const SEM_REG_ENTRY = 96, SEM_REG_MAX = 32, SEM_NAME_BYTES = 64;
  const REG_STATE = 0, REG_REFS = 4, REG_UNLINKED = 8,
    REG_NAMELEN = 12, REG_SEM = 16, REG_NAME = 32;

  function regLock(reg) {
    let spins = 0;
    for (;;) {
      if (cas(reg, 0, 1) === 0) return;
      if (++spins >= 2048) {
        spins = 0;
        rtServicePending(rt);
        const v = load(reg);
        if (v !== 0) Atomics.wait(view(), reg / 4, v, 1);
      }
    }
  }

  function regUnlock(reg) {
    store(reg, 0);
    Atomics.notify(view(), reg / 4, 1);
  }

  function semRegistry(create) {
    let reg = load(HDR_SEM_REGISTRY);
    if (!reg && create) {
      const candidate = rtRegionAlloc(rt, SEM_REG_MAX * SEM_REG_ENTRY + 4, 4);
      // The candidate is private until the CAS publishes it:
      // put the lock word and every entry's state word at
      // their zero values explicitly rather than depending on
      // the allocator's zeroing.
      store(candidate, 0);
      for (let i = 0; i < SEM_REG_MAX; i += 1) {
        store(regEntry(candidate, i) + REG_STATE, 0);
      }
      if (cas(HDR_SEM_REGISTRY, 0, candidate) !== 0) {
        // Another worker published first; its table is the
        // registry and this candidate goes back to the pool.
        rtRegionFree(rt, candidate, SEM_REG_MAX * SEM_REG_ENTRY + 4, 4);
        reg = load(HDR_SEM_REGISTRY);
      } else {
        reg = candidate;
      }
    }
    return reg;
  }

  function regEntry(reg, i) { return reg + 4 + i * SEM_REG_ENTRY; }

  function regFind(reg, nameBytes) {
    for (let i = 0; i < SEM_REG_MAX; i += 1) {
      const e = regEntry(reg, i);
      if (load(e + REG_STATE) !== 1) continue;
      if (load(e + REG_UNLINKED) !== 0) continue;
      if (load(e + REG_NAMELEN) !== nameBytes.length) continue;
      const mem = new Uint8Array(rt.memory.buffer);
      let same = true;
      for (let j = 0; j < nameBytes.length; j += 1) {
        if (mem[e + REG_NAME + j] !== nameBytes[j]) { same = false; break; }
      }
      if (same) return e;
    }
    return 0;
  }

  function regFreeSlot(reg) {
    for (let i = 0; i < SEM_REG_MAX; i += 1) {
      const e = regEntry(reg, i);
      if (load(e + REG_STATE) === 0) return e;
    }
    return 0;
  }

  function regBySem(reg, s) {
    for (let i = 0; i < SEM_REG_MAX; i += 1) {
      const e = regEntry(reg, i);
      if (load(e + REG_STATE) === 1 && e + REG_SEM === s) return e;
    }
    return 0;
  }

  function readNameBytes(namePtr) {
    const mem = new Uint8Array(rt.memory.buffer);
    let end = namePtr;
    while (end < mem.length && mem[end] !== 0) end += 1;
    return mem.slice(namePtr, end);
  }

  const shims = {
    pthread_create(threadPtr, attr, startSlot, arg) {
      rtServicePending(rt);
      let detached = 0;
      if (attr) {
        detached = rt.readI32(attr);
        if (detached !== 0 && detached !== 1) return EINVAL;
      }
      let id, recordAddr, keyAddr;
      const regions = {};
      try {
        id = Atomics.add(view(), HDR_TID_COUNTER / 4, 1) + 1;
        recordAddr = rtRegionAlloc(rt, 32, 4);
        for (let i = 0; i < 32; i += 4) rt.writeI32(recordAddr + i, 0);
        if (detached) rt.writeI32(recordAddr + TR_DETACHED, 1);
        keyAddr = rtRegionAlloc(rt, PTHREAD_KEYS_MAX * 4, 4);
        for (const wrec of rt.records.values()) {
          const region = { stackBase: null, tlsArea: 0 };
          if (wrec.meta.stackSize !== undefined) {
            region.stackBase = rtRegionAlloc(rt, wrec.meta.stackSize, 16);
          }
          if (wrec.meta.tlsSize > 0) region.tlsArea = rtTlsAlloc(rt, wrec);
          regions[wrec.canonical] = region;
        }
        // Registration completes before the id is handed
        // out (§6.6): block ensured, entry written, and only
        // then the spawn message and the caller's threadPtr.
        rtDirSet(rt, id, recordAddr);
      } catch {
        return EAGAIN;
      }
      rt.port.postMessage({
        type: 'thread-spawn', threadId: id, slot: startSlot, arg,
        detached, recordAddr, keyArrayAddr: keyAddr, regions,
      });
      rt.writeI32(threadPtr, id);
      return 0;
    },
    pthread_join(target, retvalPtr) {
      if (target === rt.my.id) return EDEADLK;
      if (rt.joined.has(target)) return EINVAL;
      const recordAddr = rtDirGet(rt, target);
      if (!recordAddr) return ESRCH;
      if (rt.detachedLocal.has(target) ||
          rt.readI32(recordAddr + TR_DETACHED) !== 0) return EINVAL;
      // One joiner process-wide (§6.2): the claim word is
      // CASed, so a second joiner — in any worker — gets
      // EINVAL, and the tombstone outlives the record's reap.
      if (cas(recordAddr + TR_JOIN_CLAIMED, 0, 1) !== 0) return EINVAL;
      rt.joined.add(target);
      rtWaitLoop(rt, () => load(recordAddr + TR_STATE) === 1);
      if (retvalPtr) rt.writeI32(retvalPtr, load(recordAddr + TR_EXIT));
      rt.port.postMessage({ type: 'thread-reap', threadId: target });
      return 0;
    },
    pthread_detach(target) {
      const recordAddr = rtDirGet(rt, target);
      if (!recordAddr) return ESRCH;
      if (rt.detachedLocal.has(target)) return EINVAL;
      rt.detachedLocal.add(target);
      store(recordAddr + TR_DETACHED, 1);
      if (load(recordAddr + TR_STATE) === 1) {
        rt.port.postMessage({ type: 'thread-reap', threadId: target });
      }
      return 0;
    },
    pthread_self() { return rt.my.id; },
    pthread_equal(a, b) { return a === b ? 1 : 0; },
    pthread_exit(value) { throw new ThreadExitSignal(value | 0); },

    pthread_mutex_init(addr, attr) {
      let kind = 0;
      if (attr) {
        kind = rt.readI32(attr);
        if (kind !== 0 && kind !== 1 && kind !== 2) return EINVAL;
      }
      store(addr, 0); store(addr + 4, 0); store(addr + 8, 0);
      store(addr + 12, kind);
      return 0;
    },
    pthread_mutex_destroy(addr) {
      if (load(addr) !== 0) return EBUSY;
      store(addr + 12, -1);
      return 0;
    },
    pthread_mutex_lock(addr) { return mutexLockLoop(addr, null); },
    pthread_mutex_timedlock(addr, abstimePtr) {
      if (!abstimePtr) return EINVAL;
      return mutexLockLoop(addr, abstimeToDateMs(rt, abstimePtr));
    },
    pthread_mutex_trylock(addr) {
      const kind = load(addr + 12);
      if (kind === -1) return EINVAL;
      const state = load(addr);
      if (state === 0) {
        if (cas(addr, 0, 1) === 0) {
          store(addr + 4, rt.my.id);
          store(addr + 8, 1);
          return 0;
        }
        return EBUSY;
      }
      if (load(addr + 4) === rt.my.id && kind === 2) {
        const count = load(addr + 8) + 1;
        if (count <= 0) return EDEADLK;
        store(addr + 8, count);
        return 0;
      }
      return EBUSY;
    },
    pthread_mutex_unlock(addr) { return mutexUnlockImpl(addr); },

    pthread_cond_init(addr, attr) {
      let clock = 0;
      if (attr) {
        clock = rt.readI32(attr);
        if (clock !== 0 && clock !== 1) return EINVAL;
      }
      store(addr, 0); store(addr + 4, 0); store(addr + 8, clock);
      store(addr + 12, 0);
      return 0;
    },
    pthread_cond_destroy(addr) {
      if (load(addr + 4) !== 0) return EBUSY;
      return 0;
    },
    pthread_cond_wait(condAddr, mutexAddr) {
      return condWaitImpl(condAddr, mutexAddr, null);
    },
    pthread_cond_timedwait(condAddr, mutexAddr, abstimePtr) {
      if (!abstimePtr) return EINVAL;
      const clock = load(condAddr + 8);
      const abstimeMs = abstimeToDateMs(rt, abstimePtr);
      const deadline = clock === 1
        ? Date.now() + (abstimeMs - performance.now()) : abstimeMs;
      return condWaitImpl(condAddr, mutexAddr, deadline);
    },
    pthread_cond_signal(addr) {
      Atomics.add(view(), addr / 4, 1);
      Atomics.notify(view(), addr / 4, 1);
      return 0;
    },
    pthread_cond_broadcast(addr) {
      Atomics.add(view(), addr / 4, 1);
      Atomics.notify(view(), addr / 4, Number.MAX_SAFE_INTEGER);
      return 0;
    },

    pthread_once(addr, routineSlot) {
      const state = load(addr);
      if (state === 2) return 0;
      if (state === 0 && cas(addr, 0, 1) === 0) {
        const fn = rt.table.get(routineSlot);
        if (typeof fn === 'function') fn();
        store(addr, 2);
        Atomics.notify(view(), addr / 4, Number.MAX_SAFE_INTEGER);
        return 0;
      }
      rtWaitLoop(rt, () => load(addr) === 2);
      return 0;
    },

    pthread_spin_init(addr) { store(addr, 0); return 0; },
    pthread_spin_destroy(addr) {
      if (load(addr) !== 0) return EBUSY;
      return 0;
    },
    pthread_spin_lock(addr) {
      let spins = 0;
      for (;;) {
        if (cas(addr, 0, 1) === 0) return 0;
        // A real spin, with an occasional bounded pause (§6.5).
        if (++spins >= 2048) {
          spins = 0;
          rtServicePending(rt);
          const v = load(addr);
          if (v !== 0) Atomics.wait(view(), addr / 4, v, 1);
        }
      }
    },
    pthread_spin_trylock(addr) {
      return cas(addr, 0, 1) === 0 ? 0 : EBUSY;
    },
    pthread_spin_unlock(addr) { store(addr, 0); return 0; },

    pthread_key_create(keyPtr, dtorSlot) {
      const idx = Atomics.add(view(), HDR_KEY_COUNTER / 4, 1);
      if (idx >= PTHREAD_KEYS_MAX) {
        Atomics.sub(view(), HDR_KEY_COUNTER / 4, 1);
        return EAGAIN;
      }
      if (dtorSlot) {
        Atomics.store(view(), (rt.boot.keyTableAddr + idx * 4) / 4, dtorSlot);
      }
      rt.writeI32(keyPtr, idx);
      return 0;
    },
    pthread_key_delete(key) {
      if (key < 0 || key >= PTHREAD_KEYS_MAX) return EINVAL;
      if (Atomics.load(view(), (rt.boot.keyTableAddr + key * 4) / 4) === 0 &&
          key >= load(HDR_KEY_COUNTER)) return EINVAL;
      Atomics.store(view(), (rt.boot.keyTableAddr + key * 4) / 4, 0);
      return 0;
    },
    pthread_setspecific(key, value) {
      if (key < 0 || key >= PTHREAD_KEYS_MAX) return EINVAL;
      rt.writeI32(keyArray() + key * 4, value | 0);
      return 0;
    },
    pthread_getspecific(key) {
      if (key < 0 || key >= PTHREAD_KEYS_MAX) return 0;
      if (!rt.my.keyArrayAddr) return 0;
      return rt.readI32(rt.my.keyArrayAddr + key * 4);
    },

    pthread_attr_init(attr) {
      for (let i = 0; i < 16; i += 4) rt.writeI32(attr + i, 0);
      return 0;
    },
    pthread_attr_destroy() { return 0; },
    pthread_attr_setdetachstate(attr, value) {
      if (value !== 0 && value !== 1) return EINVAL;
      rt.writeI32(attr, value);
      return 0;
    },
    pthread_attr_getdetachstate(attr, ptr) {
      rt.writeI32(ptr, rt.readI32(attr) ? 1 : 0);
      return 0;
    },
    pthread_mutexattr_init(attr) { rt.writeI32(attr, 0); return 0; },
    pthread_mutexattr_destroy() { return 0; },
    pthread_mutexattr_settype(attr, kind) {
      if (kind !== 0 && kind !== 1 && kind !== 2) return EINVAL;
      rt.writeI32(attr, kind);
      return 0;
    },
    pthread_mutexattr_gettype(attr, ptr) {
      rt.writeI32(ptr, rt.readI32(attr));
      return 0;
    },
    pthread_condattr_init(attr) { rt.writeI32(attr, 0); return 0; },
    pthread_condattr_destroy() { return 0; },
    pthread_condattr_setclock(attr, clock) {
      if (clock !== 0 && clock !== 1) return EINVAL;
      rt.writeI32(attr, clock);
      return 0;
    },
    pthread_condattr_getclock(attr, ptr) {
      rt.writeI32(ptr, rt.readI32(attr));
      return 0;
    },

    // -- semaphores (§6.7) --
    sem_init(s, pshared, value) {
      value |= 0;
      if (value < 0 || value > SEM_VALUE_MAX) return semFail(EINVAL);
      store(s, value);
      store(s + 4, 0);
      store(s + 8, pshared | 0);
      store(s + 12, 0);
      return 0;
    },
    sem_destroy(s) {
      if (load(s + 12) === -1) return semFail(EINVAL);
      if (load(s + 4) > 0) return semFail(EBUSY);
      store(s + 12, -1);
      return 0;
    },
    sem_wait(s) { return semWaitLoop(s, null); },
    sem_trywait(s) {
      if (load(s + 12) === -1) return semFail(EINVAL);
      for (;;) {
        const v = load(s);
        if (v <= 0) return semFail(EAGAIN);
        if (cas(s, v, v - 1) === v) return 0;
      }
    },
    sem_timedwait(s, abstimePtr) {
      if (!abstimePtr) return semFail(EINVAL);
      return semWaitLoop(s, abstimeToDateMs(rt, abstimePtr));
    },
    sem_post(s) {
      if (load(s + 12) === -1) return semFail(EINVAL);
      for (;;) {
        const v = load(s);
        if (v >= SEM_VALUE_MAX) return semFail(EOVERFLOW);
        if (cas(s, v, v + 1) === v) {
          Atomics.notify(view(), s / 4, 1);
          return 0;
        }
      }
    },
    sem_getvalue(s, svalPtr) {
      if (load(s + 12) === -1) return semFail(EINVAL);
      const v = load(s);
      rt.writeI32(svalPtr, v > 0 ? v : 0);
      return 0;
    },
    sem_open(namePtr, oflag, vaPtr) {
      const O_CREAT = 0o100, O_EXCL = 0o200;
      const nameBytes = readNameBytes(namePtr);
      if (nameBytes.length === 0) return semFail(EINVAL);
      if (nameBytes.length > SEM_NAME_BYTES - 1) {
        return semFail(ENAMETOOLONG);
      }
      const reg = semRegistry(true);
      regLock(reg);
      try {
        const found = regFind(reg, nameBytes);
        if (found) {
          if ((oflag & (O_CREAT | O_EXCL)) === (O_CREAT | O_EXCL)) {
            return semFail(EEXIST);
          }
          Atomics.add(view(), (found + REG_REFS) / 4, 1);
          return found + REG_SEM;
        }
        if (!(oflag & O_CREAT)) return semFail(ENOENT);
        const value = rt.readI32(vaPtr + 4);
        if (value < 0 || value > SEM_VALUE_MAX) return semFail(EINVAL);
        const e = regFreeSlot(reg);
        if (!e) return semFail(ENOSPC);
        store(e + REG_STATE, 1);
        store(e + REG_REFS, 1);
        store(e + REG_UNLINKED, 0);
        store(e + REG_NAMELEN, nameBytes.length);
        store(e + REG_SEM, value);
        store(e + REG_SEM + 4, 0);
        store(e + REG_SEM + 8, 1);
        store(e + REG_SEM + 12, 0);
        const mem = new Uint8Array(rt.memory.buffer);
        mem.set(nameBytes, e + REG_NAME);
        mem[e + REG_NAME + nameBytes.length] = 0;
        return e + REG_SEM;
      } finally {
        regUnlock(reg);
      }
    },
    sem_close(s) {
      const reg = semRegistry(false);
      if (!reg) return semFail(EINVAL);
      regLock(reg);
      try {
        const e = regBySem(reg, s);
        if (!e) return semFail(EINVAL);
        const refs = Atomics.sub(view(), (e + REG_REFS) / 4, 1) - 1;
        if (refs <= 0 && load(e + REG_UNLINKED) !== 0) {
          store(e + REG_STATE, 0);
        }
        return 0;
      } finally {
        regUnlock(reg);
      }
    },
    sem_unlink(namePtr) {
      const nameBytes = readNameBytes(namePtr);
      const reg = semRegistry(false);
      if (!reg) return semFail(ENOENT);
      regLock(reg);
      try {
        const e = regFind(reg, nameBytes);
        if (!e) return semFail(ENOENT);
        if (load(e + REG_REFS) > 0) {
          store(e + REG_UNLINKED, 1);
        } else {
          store(e + REG_STATE, 0);
        }
        return 0;
      } finally {
        regUnlock(reg);
      }
    },

    // -- read-write locks (§6.8) --
    pthread_rwlock_init(rw, attrPtr) {
      void attrPtr; // pshared has no second scope to select
      store(rw, 0);
      store(rw + 4, 0);
      store(rw + 8, 0);
      store(rw + 12, 0);
      return 0;
    },
    pthread_rwlock_destroy(rw) {
      if (load(rw + 12) === -1) return EINVAL;
      if (load(rw) !== 0 || load(rw + 8) !== 0) return EBUSY;
      store(rw + 12, -1);
      return 0;
    },
    pthread_rwlock_rdlock(rw) { return rwLockLoop(rw, false, null); },
    pthread_rwlock_tryrdlock(rw) {
      const got = rwTryAcquire(rw, false);
      return got === null ? EBUSY : got;
    },
    pthread_rwlock_timedrdlock(rw, abstimePtr) {
      if (!abstimePtr) return EINVAL;
      return rwLockLoop(rw, false, abstimeToDateMs(rt, abstimePtr));
    },
    pthread_rwlock_wrlock(rw) { return rwLockLoop(rw, true, null); },
    pthread_rwlock_trywrlock(rw) {
      const got = rwTryAcquire(rw, true);
      return got === null ? EBUSY : got;
    },
    pthread_rwlock_timedwrlock(rw, abstimePtr) {
      if (!abstimePtr) return EINVAL;
      return rwLockLoop(rw, true, abstimeToDateMs(rt, abstimePtr));
    },
    pthread_rwlock_unlock(rw) {
      if (load(rw + 12) === -1) return EINVAL;
      const state = load(rw);
      if (state === -1) {
        if (load(rw + 4) !== rt.my.id) return EPERM;
        // Clear the writer word before the state word, so a
        // claim that lands after the state reads free writes
        // its own writer word last.
        store(rw + 4, 0);
        store(rw, 0);
        Atomics.notify(view(), rw / 4, 1);
        return 0;
      }
      if (state > 0) {
        for (;;) {
          const cur = load(rw);
          if (cur <= 0) return EINVAL;
          if (cas(rw, cur, cur - 1) === cur) {
            if (cur - 1 === 0) Atomics.notify(view(), rw / 4, 1);
            return 0;
          }
        }
      }
      return EINVAL;
    },
    pthread_rwlockattr_init(attr) { store(attr, 0); return 0; },
    pthread_rwlockattr_destroy(attr) { void attr; return 0; },
    pthread_rwlockattr_setpshared(attr, pshared) {
      if (pshared !== 0 && pshared !== 1) return EINVAL;
      store(attr, pshared);
      return 0;
    },
    pthread_rwlockattr_getpshared(attr, ptr) {
      rt.writeI32(ptr, load(attr));
      return 0;
    },

    // -- barriers (§6.9) --
    pthread_barrier_init(b, attrPtr, count) {
      count |= 0;
      if (count <= 0) return EINVAL;
      void attrPtr; // pshared has no second scope to select
      store(b, count);
      store(b + 4, 0);
      store(b + 8, 0);
      store(b + 12, 0);
      return 0;
    },
    pthread_barrier_destroy(b) {
      if (load(b + 12) === -1 || load(b) === 0) return EINVAL;
      if (load(b + 8) !== 0) return EBUSY;
      store(b + 12, -1);
      return 0;
    },
    pthread_barrier_wait(b) {
      if (load(b + 12) === -1 || load(b) === 0) return EINVAL;
      const count = load(b);
      // The arrival itself is the membership record: the
      // sequence value it lands fixes its round, with no
      // window where a round can complete around an arrival
      // that has not registered yet.
      const seq = (Atomics.add(view(), (b + 4) / 4, 1) + 1) >>> 0;
      if (seq % count === 0) {
        // Last arrival of the round: the sequence has already
        // passed the round's end; wake its waiters.
        Atomics.notify(view(), (b + 4) / 4);
        return -1; // PTHREAD_BARRIER_SERIAL_THREAD
      }
      const releaseAt = (Math.floor((seq - 1) / count) + 1) * count;
      Atomics.add(view(), (b + 8) / 4, 1);
      for (;;) {
        rtServicePending(rt);
        if ((load(b + 4) >>> 0) >= releaseAt) break;
        const v = load(b + 4);
        if ((v >>> 0) >= releaseAt) break;
        Atomics.wait(view(), (b + 4) / 4, v, POLL_MS);
      }
      Atomics.sub(view(), (b + 8) / 4, 1);
      return 0;
    },
    pthread_barrierattr_init(attr) { store(attr, 0); return 0; },
    pthread_barrierattr_destroy(attr) { void attr; return 0; },
    pthread_barrierattr_setpshared(attr, pshared) {
      if (pshared !== 0 && pshared !== 1) return EINVAL;
      store(attr, pshared);
      return 0;
    },
    pthread_barrierattr_getpshared(attr, ptr) {
      rt.writeI32(ptr, load(attr));
      return 0;
    },

    sched_yield() { return 0; },
    ...schedShims,
  };
  return shims;
}

// -- the worker's dlfcn (§5.4 from the requesting side) --

/** A replica already loaded into this worker, by library name:
 *  the same name forms the coordinator resolves (as spelled,
 *  then with the '.tinyc.js' extension, then with the 'lib'
 *  prefix), matched against the file names of loaded units.
 *  This is a lookup among loaded replicas only — never a
 *  resolution against the filesystem: where a name lives is
 *  the coordinator's decision, and a replica may sit at any
 *  canonical the search_dirs order produced. */
function rtModuleByName(rt, name) {
  for (const form of rt.helpers.libraryNameForms(name)) {
    const wrec = rt.byName.get(form);
    if (wrec) return wrec;
  }
  return null;
}

function createWorkerDlfcn(rt) {
  const ctx = () => rt.shimCtx;
  function setDlerror(message) { rt.dlerror = message; }
  function writeDlerror() {
    const m = new Uint8Array(rt.memory.buffer);
    const bytes = rtEncoder.encode(rt.dlerror);
    const n = Math.min(bytes.length, 255);
    m.set(bytes.subarray(0, n), 256);
    m[256 + n] = 0;
  }
  return {
    dlopen(pathPtr, flags) {
      if (!pathPtr) {
        const main = rt.mainCanonical
          ? rt.records.get(rt.mainCanonical) : null;
        return main ? main.handle : 0;
      }
      const path = ctx().readCString(pathPtr);
      // Already loaded: find the replica by name, not by a
      // canonical derived here — the coordinator may have
      // placed it anywhere its search_dirs order produced
      // (a name is not a path, and this worker never resolves
      // one). A path spelling finds nothing by name and falls
      // through to the coordinator, which fails it by name.
      const existing = rtModuleByName(rt, path);
      if (existing) return existing.handle;
      // Ask the coordinator to lay the module out; this call
      // waits in the §5.3 loop, servicing the very task it
      // waits for, and returns only once every context holds
      // its replica and the inits have run (§5.4).
      const cb = rt.boot.controlAddr;
      const prevSeq = rt.readI32(cb + CB_LOAD_SEQ);
      rt.port.postMessage({
        type: 'dlopen-request', path, flags, fromTid: rt.my.id,
      });
      for (;;) {
        rtServicePending(rt);
        const task = rt.lastTask;
        if (task && task.seq > prevSeq && task.requester === rt.my.id) {
          if (task.failed) { setDlerror(task.error); return 0; }
          if (rt.readI32(cb + CB_LOAD_DONE) >= task.seq) {
            // The load task's header carries the requested
            // module's handle: take the replica by handle, not
            // by a canonical derived here — the coordinator
            // placed it, and its path is whatever the search
            // order produced. The by-name fallback covers a
            // load whose delta was empty (the module was
            // already loaded when the coordinator laid it out,
            // so the task carries handle 0): the replica is
            // registered by name either way.
            const wrec = rt.byHandle.get(task.handle)
              ?? rtModuleByName(rt, path);
            if (wrec) return wrec.handle;
            setDlerror(`tinyc: dlopen: "${path}" did not load`);
            return 0;
          }
        }
        const view = rt.view();
        const v = Atomics.load(view, cb / 4);
        Atomics.wait(view, cb / 4, v, POLL_MS);
      }
    },
    dlsym(handle, namePtr) {
      const name = ctx().readCString(namePtr);
      let found = null;
      if (handle === 0) {
        for (const wrec of rt.records.values()) {
          if (!wrec.global && wrec.canonical !== rt.mainCanonical) continue;
          const e = wrec.exports.get(name);
          if (e) { found = { wrec, entry: e }; break; }
        }
      } else {
        const wrec = rt.byHandle.get(handle);
        const e = wrec && wrec.exports.get(name);
        if (e) found = { wrec, entry: e };
      }
      if (!found) {
        setDlerror(`tinyc: dlsym: symbol "${name}" not found`);
        return 0;
      }
      const { wrec, entry } = found;
      if (entry.tls) return rtTlsArea(rt, wrec) + entry.value;
      return entry.kind === 0
        ? wrec.tableBase + entry.value
        : wrec.memoryBase + entry.value;
    },
    dlclose(handle) {
      // Accounting and finalization are the coordinator's
      // (§5.1); the note is fire-and-forget.
      rt.port.postMessage({ type: 'dlclose-note', handle });
      return 0;
    },
    dlerror() {
      if (!rt.dlerror) return 0;
      writeDlerror();
      rt.dlerror = '';
      return 256;
    },
  };
}
