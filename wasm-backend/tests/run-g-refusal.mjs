// run-g-refusal.mjs - product assertions for test-g-refusal.c.
// The modules written by the state that survived a -g refusal (and
// by the -g0 / plain states after it) must be valid and run: the
// refusal is an option-time error, never a wedged compiler.
import { readFile } from 'node:fs/promises';

let failures = 0;
function check(name, cond) {
  console.log((cond ? 'PASS: ' : 'FAIL: ') + name);
  if (!cond) failures++;
}

async function run(path) {
  const bytes = await readFile(new URL(path, import.meta.url));
  const { instance } = await WebAssembly.instantiate(bytes, {});
  return instance.exports.probe_main();
}

check('product of the -g-refused state runs (42)',
  await run('./g-plain.wasm') === 42);
check('-g0 product runs (42)', await run('./g-g0.wasm') === 42);
check('plain product after the refusals runs (42)',
  await run('./g-after.wasm') === 42);

console.log(failures
  ? `run-g-refusal: ${failures} failure(s)`
  : 'run-g-refusal: all assertions passed');
process.exit(failures ? 1 : 0);
