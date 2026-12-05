import { readFileSync } from 'node:fs';
import assert from 'node:assert';
import { parseUnit, instantiateUnit } from './unit-run.mjs';

const unit = parseUnit(readFileSync(process.argv[2]));
// The miscompilation's fingerprint: a direct call invented an
// import named after the pointer variable / array.  A correct
// dylink body imports only the four standard host entries
// (memory, the indirect function table and the two base globals)
// and nothing else.
assert.deepStrictEqual(WebAssembly.Module.imports(unit.module), [
  { module: 'env', name: 'memory', kind: 'memory' },
  { module: 'env', name: '__indirect_function_table', kind: 'table' },
  { module: 'env', name: '__memory_base', kind: 'global' },
  { module: 'env', name: '__table_base', kind: 'global' },
]);
const { exports } = instantiateUnit(unit);
const bad = exports.probe();
console.log('fpcall probe() bad-mask =', bad);
assert.strictEqual(bad, 0);
console.log('FPCALL ASSERTIONS PASSED');
