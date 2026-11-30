// run-late-dylink.mjs - assertions for the modules that
// test-late-dylink.c produced from the browser's TinycState.run
// sequence (MEMORY output type at compile time, EXE at run
// time).  The dylink flavor follows the output type - MEMORY
// and EXE produce a main module, DLL a side module - and the
// form is settled by the set-output-type call that precedes
// compiling; between main and side it may still be re-decided
// at output time.
//   early:    the dylink main module must validate, instantiate
//             with the process imports, and answer() == 42.
//   redecide: MEMORY at compile time, DLL at output time: the
//             output must succeed and carry flavor 2 (side).
import { spawnSync } from 'node:child_process';
import { existsSync, readFileSync, rmSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

const dir = dirname(fileURLToPath(import.meta.url));
let failures = 0;
function check(name, cond) {
  console.log((cond ? 'PASS: ' : 'FAIL: ') + name);
  if (!cond) failures++;
}

function runMode(mode, out) {
  rmSync(out, { force: true });
  const r = spawnSync(join(dir, 'test-late-dylink'), [mode, out],
    { encoding: 'utf8' });
  return { rc: r.status, stdout: r.stdout, stderr: r.stderr };
}

/** Decode a dylink unit file: the envelope registers one JSON
 *  object (the text between the first "{" and the last "}") whose
 *  "body" field is the module's base64, whose "flavor" is 1 for
 *  a main module and 2 for a side module, and whose "table_size"
 *  is the number of function-table slots the module reserves
 *  past the reserved slot 0. Returns { bytes, flavor, tableSize }
 *  or null. */
function unitBody(path) {
  const text = readFileSync(path, 'utf8');
  const start = text.indexOf('{');
  const end = text.lastIndexOf('}');
  if (start < 0 || end <= start) return null;
  const meta = JSON.parse(text.slice(start, end + 1));
  if (typeof meta.body !== 'string') return null;
  return {
    bytes: Buffer.from(meta.body, 'base64'),
    flavor: meta.flavor | 0,
    tableSize: meta.table_size | 0,
  };
}

const earlyOut = join(dir, 'ld-early.wasm');
const early = runMode('early', earlyOut);
check('early: output succeeds', early.rc === 0);
check('early: output file exists', existsSync(earlyOut));
let earlyUnit = null;
try {
  earlyUnit = unitBody(earlyOut);
} catch { /* null */ }
check('early: unit file parses to a body', earlyUnit !== null);
if (earlyUnit) {
  check('early: flavor is 1 (main)', earlyUnit.flavor === 1);
  const earlyBytes = earlyUnit.bytes;
  let mod = null;
  try { mod = new WebAssembly.Module(earlyBytes); } catch { /* null */ }
  check('early: dylink main module validates', mod !== null);
  if (mod) {
    const memory = new WebAssembly.Memory({ initial: 2 });
    // Slot 0 is reserved; the module's functions land at
    // __table_base (1) and up, table_size slots in all.
    const table = new WebAssembly.Table({
      initial: 1 + earlyUnit.tableSize, element: 'anyfunc' });
    const inst = new WebAssembly.Instance(mod, {
      env: {
        memory,
        __indirect_function_table: table,
        __memory_base: new WebAssembly.Global(
          { value: 'i32', mutable: false }, 0),
        __table_base: new WebAssembly.Global(
          { value: 'i32', mutable: false }, 1),
      },
    });
    inst.exports.__tinyc_dylink_init();
    check('early: answer() == 42', inst.exports.answer() === 42);
  }
}

const reOut = join(dir, 'ld-redecide.wasm');
const re = runMode('redecide', reOut);
check('redecide: output succeeds', re.rc === 0);
check('redecide: output file exists', existsSync(reOut));
let reUnit = null;
try {
  reUnit = unitBody(reOut);
} catch { /* null */ }
check('redecide: unit file parses to a body', reUnit !== null);
if (reUnit) {
  check('redecide: flavor is 2 (side)', reUnit.flavor === 2);
  let mod = null;
  try { mod = new WebAssembly.Module(reUnit.bytes); } catch { /* null */ }
  check('redecide: dylink side module validates', mod !== null);
}

console.log(failures
  ? `run-late-dylink: ${failures} failure(s)`
  : 'run-late-dylink: all assertions passed');
process.exit(failures ? 1 : 0);
