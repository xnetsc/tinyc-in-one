#!/usr/bin/env node
/* The no-JSPI leg of the coroutine suite case: run the
 * compiled coro_ucontext guest in an engine with JSPI
 * removed (WebAssembly.promising and WebAssembly.Suspending
 * deleted before the package loads), and require the first
 * coroutine switch to fail with the named error — the
 * surface's documented behavior where JSPI is absent
 * (Firefox and Safari today): a named failure, never a
 * silent degradation.
 *
 * Usage: node run-coro-nojspi.mjs <compiled-guest-file>
 * Prints "ok coro-nojspi" and exits 0 on the expected
 * failure; anything else is a FAIL.
 */
import fs from 'node:fs';

delete WebAssembly.promising;
delete WebAssembly.Suspending;
if (typeof WebAssembly.promising === 'function' ||
    typeof WebAssembly.Suspending === 'function') {
  console.log('FAIL coro-nojspi: JSPI globals could not be removed');
  process.exit(1);
}

const guestPath = process.argv[2];
if (!guestPath) {
  console.log('FAIL coro-nojspi: usage: run-coro-nojspi.mjs <guest>');
  process.exit(1);
}

const { createProcess } = await import('../index.mjs');
const bytes = fs.readFileSync(guestPath);
let text = '';
const proc = createProcess({
  threads: true,
  threadTier: 'simulated',
  io: {
    out: (t) => { text += t; },
    err: (t) => { text += t; },
  },
});
let err = null;
try {
  await proc.runMainModule(bytes);
} catch (e) {
  err = e;
}
if (!err) {
  console.log(`FAIL coro-nojspi: run unexpectedly succeeded; output: ${text}`);
  process.exit(1);
}
const msg = String(err.message ?? err);
if (!msg.includes('coroutine switching') ||
    !msg.includes('WebAssembly.promising (JSPI)')) {
  console.log(`FAIL coro-nojspi: error does not name the cause: ${msg}`);
  process.exit(1);
}
console.log('ok coro-nojspi');
process.exit(0);
