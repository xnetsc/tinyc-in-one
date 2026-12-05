import assert from 'node:assert';
import { loadUnitFile } from './unit-run.mjs';

const { exports } = loadUnitFile(process.argv[2]);
const bad = exports.probe();
console.log('static-inline probe() bad-mask =', bad);
assert.strictEqual(bad, 0);
console.log('STATIC INLINE ASSERTIONS PASSED');
