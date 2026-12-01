// run-late-dylink.mjs - assertions for the modules that
// test-late-dylink.c produced from the browser's TinycState.run
// sequence (MEMORY output type at compile time, EXE at run
// time).  The output form is derived from the link's content,
// never from a mode switch (round 21, user-settled): DLL
// (-shared) is a side module; an executable is a dylink main
// module when the link consumed an import library (a recorded
// needed unit) or references a process-runtime entry point
// (the dlfcn and pthread surfaces); anything else is a
// standalone raw module.
//   early:    a bare program: the output must be a standalone
//             raw wasm module - no unit envelope - that
//             validates, instantiates with no imports, and
//             answer() == 42.
//   loader:   a program that calls dlopen: the output must be
//             a dylink main module (flavor 1) that validates,
//             instantiates with the process imports (plus a
//             dlopen stub), and answer() == 42.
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
 *  past the reserved slot 0. Returns { bytes, flavor, tableSize,
 *  memSize } or null. */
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
    memSize: meta.mem_size | 0,
  };
}

/** A standalone raw wasm module: the file starts with the
 *  wasm magic and carries no unit envelope. */
function isRawWasm(path) {
  const buf = readFileSync(path);
  return buf.length > 4 && buf[0] === 0x00 && buf[1] === 0x61
    && buf[2] === 0x73 && buf[3] === 0x6d;
}

const earlyOut = join(dir, 'ld-early.wasm');
const early = runMode('early', earlyOut);
check('early: output succeeds', early.rc === 0);
check('early: output file exists', existsSync(earlyOut));
check('early: output is a raw wasm module', isRawWasm(earlyOut));
let earlyUnit = null;
try {
  earlyUnit = unitBody(earlyOut);
} catch { /* null */ }
check('early: output is not a unit envelope', earlyUnit === null);
if (isRawWasm(earlyOut)) {
  const earlyBytes = readFileSync(earlyOut);
  let mod = null;
  try { mod = new WebAssembly.Module(earlyBytes); } catch { /* null */ }
  check('early: standalone module validates', mod !== null);
  if (mod) {
    check('early: standalone module has no imports',
      WebAssembly.Module.imports(mod).length === 0);
    const inst = new WebAssembly.Instance(mod, {});
    check('early: answer() == 42', inst.exports.answer() === 42);
  }
}

const loaderOut = join(dir, 'ld-loader.wasm');
const loader = runMode('loader', loaderOut);
check('loader: output succeeds', loader.rc === 0);
check('loader: output file exists', existsSync(loaderOut));
let loaderUnit = null;
try {
  loaderUnit = unitBody(loaderOut);
} catch { /* null */ }
check('loader: unit file parses to a body', loaderUnit !== null);
if (loaderUnit) {
  check('loader: flavor is 1 (main)', loaderUnit.flavor === 1);
  const loaderBytes = loaderUnit.bytes;
  let mod = null;
  try { mod = new WebAssembly.Module(loaderBytes); } catch { /* null */ }
  check('loader: dylink main module validates', mod !== null);
  if (mod) {
    // The unit metadata declares the module's memory requirement
    // (data, heap and the stack span); size the host memory from
    // that declaration.
    const memory = new WebAssembly.Memory(
      { initial: Math.ceil(loaderUnit.memSize / 65536) });
    // Slot 0 is reserved; the module's functions land at
    // __table_base (1) and up, table_size slots in all.
    const table = new WebAssembly.Table({
      initial: 1 + loaderUnit.tableSize, element: 'anyfunc' });
    const inst = new WebAssembly.Instance(mod, {
      env: {
        memory,
        __indirect_function_table: table,
        __memory_base: new WebAssembly.Global(
          { value: 'i32', mutable: false }, 0),
        __table_base: new WebAssembly.Global(
          { value: 'i32', mutable: false }, 1),
        // The program calls dlopen; the test never exercises
        // a real loader, so a stub returning NULL suffices.
        dlopen: () => 0,
      },
    });
    inst.exports.__tinyc_dylink_init();
    check('loader: answer() == 42', inst.exports.answer() === 42);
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
