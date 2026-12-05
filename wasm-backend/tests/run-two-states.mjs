// run-two-states.mjs - export-set assertions for the modules that
// test-two-states.c produced.  Each module must export exactly its
// own program's functions: the backend registry belongs to one
// output cycle of one state, so nothing compiled by an earlier
// state (or an earlier cycle of the same state, or a state that
// never output) may appear in a later module.
//
// The outputs are dylink unit envelopes: the export set is the
// unit manifest's declared function exports (kind 0), and calls
// run against the decoded body instantiated with the dylink
// host environment (memory and table sized from the manifest,
// the two base globals, the dylink initializer run first).
import { readFile } from 'node:fs/promises';

let failures = 0;
function check(name, cond) {
  console.log((cond ? 'PASS: ' : 'FAIL: ') + name);
  if (!cond) failures++;
}

async function load(path) {
  const text = await readFile(new URL(path, import.meta.url), 'utf8');
  const start = text.indexOf('{');
  const end = text.lastIndexOf('}');
  const meta = JSON.parse(text.slice(start, end + 1));
  const bytes = Buffer.from(meta.body, 'base64');
  const fns = meta.exports
    .filter((e) => e.kind === 0)
    .map((e) => e.name)
    .sort();
  const memory = new WebAssembly.Memory(
    { initial: Math.ceil((meta.mem_size | 0) / 65536) });
  const table = new WebAssembly.Table({
    initial: 1 + (meta.table_size | 0), element: 'anyfunc' });
  const env = {
    memory,
    __indirect_function_table: table,
    __memory_base: new WebAssembly.Global(
      { value: 'i32', mutable: false }, 0),
    __table_base: new WebAssembly.Global(
      { value: 'i32', mutable: false }, 1),
  };
  const mod = new WebAssembly.Module(bytes);
  const inst = new WebAssembly.Instance(mod, {
    env: new Proxy(env, {
      get: (t, k) => (k in t ? t[k] : () => 0),
    }),
  });
  if (typeof inst.exports.__tinyc_dylink_init === 'function') {
    inst.exports.__tinyc_dylink_init();
  }
  return { inst, fns };
}

const eq = (a, b) => JSON.stringify(a) === JSON.stringify(b);

const m1 = await load('./ts-m1.wasm');
check('m1 exports exactly {fa}', eq(m1.fns, ['fa']));
check('m1 fa() == 11', m1.inst.exports.fa() === 11);

const m1b = await load('./ts-m1b.wasm');
check('m1b (same program output twice) exports exactly {fa}',
  eq(m1b.fns, ['fa']));
check('m1b fa() == 11', m1b.inst.exports.fa() === 11);

const m3 = await load('./ts-m3.wasm');
check('m3 (same state, next program) exports exactly {fc}',
  eq(m3.fns, ['fc']));
check('m3 fc() == 33', m3.inst.exports.fc() === 33);

const m2 = await load('./ts-m2.wasm');
check('m2 (second state) exports exactly {fb}', eq(m2.fns, ['fb']));
check('m2 fb() == 22', m2.inst.exports.fb() === 22);

const multi = await load('./ts-multi.wasm');
check('multi (one state, two files) exports {entry, helper}',
  eq(multi.fns, ['entry', 'helper']));
check('multi entry() == 8 (helper()+1 across files)',
  multi.inst.exports.entry() === 8);

const m5 = await load('./ts-m5.wasm');
check('m5 (after an abandoned state) exports exactly {fy}',
  eq(m5.fns, ['fy']));
check('m5 fy() == 55', m5.inst.exports.fy() === 55);

console.log(failures
  ? `run-two-states: ${failures} failure(s)`
  : 'run-two-states: all assertions passed');
process.exit(failures ? 1 : 0);
