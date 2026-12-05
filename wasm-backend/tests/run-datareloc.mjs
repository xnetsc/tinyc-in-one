import assert from 'node:assert';
import { loadUnitFile } from './unit-run.mjs';

const { exports } = loadUnitFile(process.argv[2]);
const bad = exports.probe();
console.log('datareloc probe() bad-mask =', bad);
assert.strictEqual(bad, 0);
console.log('DATARELOC ASSERTIONS PASSED');
