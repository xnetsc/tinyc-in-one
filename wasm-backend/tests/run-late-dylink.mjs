// run-late-dylink.mjs - assertions for the modules that
// test-late-dylink.c produced from the browser's TinycState.run
// sequence (MEMORY output type at compile time, EXE at run
// time).  Executable output is always a dylink main module
// (flavor 1) in a unit envelope; DLL (-shared) output is a
// dylink side module (flavor 2).  The identity attributes are
// set by the link flags, not derived from the link's content.
//   early:    a bare program: the output must be a dylink main
//             module carrying the exe attribute and an empty
//             needed list, that validates, instantiates with
//             the dylink host environment, and answer() == 42.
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
    exe: meta.exe | 0,
    needed: Array.isArray(meta.needed) ? meta.needed : [],
    tableSize: meta.table_size | 0,
    memSize: meta.mem_size | 0,
  };
}

/** Instantiate a dylink main module body with the host
 *  environment the form requires: memory sized from the unit's
 *  declared requirement, the function table with slot 0
 *  reserved, and the two base globals. extraEnv adds entries
 *  (e.g. a dlopen stub). Returns the instance, after running
 *  the module's dylink initializer. */
function instantiateMain(unit, extraEnv = {}) {
  const memory = new WebAssembly.Memory(
    { initial: Math.ceil(unit.memSize / 65536) });
  const table = new WebAssembly.Table({
    initial: 1 + unit.tableSize, element: 'anyfunc' });
  const mod = new WebAssembly.Module(unit.bytes);
  const inst = new WebAssembly.Instance(mod, {
    env: {
      memory,
      __indirect_function_table: table,
      __memory_base: new WebAssembly.Global(
        { value: 'i32', mutable: false }, 0),
      __table_base: new WebAssembly.Global(
        { value: 'i32', mutable: false }, 1),
      ...extraEnv,
    },
  });
  inst.exports.__tinyc_dylink_init();
  return inst;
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
  check('early: carries the exe attribute', earlyUnit.exe === 1);
  check('early: needed list is empty', earlyUnit.needed.length === 0);
  let mod = null;
  try { mod = new WebAssembly.Module(earlyUnit.bytes); } catch { /* null */ }
  check('early: dylink main module validates', mod !== null);
  if (mod) {
    const inst = instantiateMain(earlyUnit);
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
  let mod = null;
  try { mod = new WebAssembly.Module(loaderUnit.bytes); } catch { /* null */ }
  check('loader: dylink main module validates', mod !== null);
  if (mod) {
    // The program calls dlopen; the test never exercises a real
    // loader, so a stub returning NULL suffices.
    const inst = instantiateMain(loaderUnit, { dlopen: () => 0 });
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
