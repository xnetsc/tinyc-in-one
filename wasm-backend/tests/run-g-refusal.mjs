// run-g-refusal.mjs - product assertions for test-g-refusal.c.
// The units written by the state that survived a -g refusal (and
// by the -g0 / plain states after it) must be valid and run: the
// refusal is an option-time error, never a wedged compiler.
import { loadUnitFile } from './unit-run.mjs';

let failures = 0;
function check(name, cond) {
  console.log((cond ? 'PASS: ' : 'FAIL: ') + name);
  if (!cond) failures++;
}

function run(path) {
  const { exports } = loadUnitFile(new URL(path, import.meta.url));
  return exports.probe_main();
}

check('product of the -g-refused state runs (42)',
  run('./g-plain.wasm') === 42);
check('-g0 product runs (42)', run('./g-g0.wasm') === 42);
check('plain product after the refusals runs (42)',
  run('./g-after.wasm') === 42);

console.log(failures
  ? `run-g-refusal: ${failures} failure(s)`
  : 'run-g-refusal: all assertions passed');
process.exit(failures ? 1 : 0);
