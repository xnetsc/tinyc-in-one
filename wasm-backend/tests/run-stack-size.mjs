// Guest C stack size option: -Wl,-stack=<bytes> and the wasm-ld
// spelling -Wl,-z,stack-size=<bytes> set the stack span the wasm
// linker lays out (default 64 KiB).  Pins:
//   - a 128 KiB frame traps at the default and runs at 256 KiB,
//     through both spellings and the -Wl,-stack,<bytes> form;
//   - invalid values are named errors at compile time;
//   - a dylink main unit records the picked value in its
//     metadata, the loader's manifest reader surfaces it as
//     meta.stackSize (the size its per-thread stack regions are
//     allocated with), and the unit still loads and runs.
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..');
const tcc = join(root, 'build-src', 'wasm32-tcc');
const winc = join(root, 'include');
const inc = join(root, '..', 'vendor-tinycc', 'include');
const dir = mkdtempSync(join(tmpdir(), 'stacksize-'));
const build = (args) =>
  execFileSync(tcc, args, { stdio: 'inherit', cwd: dir });
const buildErr = (args) => {
  try {
    execFileSync(tcc, args, { stdio: 'pipe', cwd: dir });
  } catch (e) {
    return String(e.stderr);
  }
  throw new Error(`expected compile failure for ${args.join(' ')}`);
};

// ---- standalone: the big frame --------------------------------
const bigSrc = join(here, 'test-bigframe.c');
const runBig = async (name) => {
  const bytes = readFileSync(join(dir, name));
  const { instance } = await WebAssembly.instantiate(bytes, {});
  return instance.exports.big_frame();
};

build(['-nostdlib', '-o', 'big-default.wasm', bigSrc]);
await assert.rejects(() => runBig('big-default.wasm'),
  WebAssembly.RuntimeError, 'default 64 KiB stack must trap');

for (const [name, opt] of [
  ['big-stack.wasm', '-Wl,-stack=262144'],
  ['big-stack-sep.wasm', '-Wl,-stack,262144'],
  ['big-z.wasm', '-Wl,-z,stack-size=262144'],
]) {
  build(['-nostdlib', opt, '-o', name, bigSrc]);
  assert.strictEqual(await runBig(name), 462, `${opt} must run the frame`);
}
console.log('standalone stack-size assertions passed');

// ---- invalid values are named errors ---------------------------
for (const [opt, pattern] of [
  ['-Wl,-stack=0', /stack size '0' out of range/],
  ['-Wl,-stack=100', /stack size '100' out of range/],
  ['-Wl,-stack=abc', /invalid stack size 'abc'/],
  ['-Wl,-stack=2147483648', /stack size '2147483648' out of range/],
  ['-Wl,-z,stack-size=65537', /stack size '65537' out of range/],
  ['-Wl,-z,stack-size=', /stack size is missing/],
]) {
  const err = buildErr(['-nostdlib', opt, '-o', 'big-bad.wasm', bigSrc]);
  assert.match(err, pattern, `${opt} must be a named error`);
}
console.log('invalid stack-size assertions passed');

// ---- dylink main: metadata carries the value -------------------
const { createProcess, manifestToLibrary } = await import(
  join(root, '..', 'packages', 'browser', 'index.mjs'));
const mainSrc = join(here, 'test-stacksize-main.c');
const compileMain = (name, opts) => {
  build(['-nostdlib', '-I', winc, '-I', inc, ...opts, '-o', name, mainSrc]);
  const text = readFileSync(join(dir, name), 'utf8');
  (0, eval)(text); // registers the unit manifest
  const manifest = globalThis.__TINYC_DYLINK_REGISTRY__[name];
  assert.ok(manifest, `${name} must register a manifest`);
  return manifestToLibrary(manifest, name).meta;
};

const metaDefault = compileMain('main-default.wasm', []);
assert.strictEqual(metaDefault.stackSize, 65536);

const metaBig = compileMain('main-stack.wasm', ['-Wl,-stack=262144']);
assert.strictEqual(metaBig.stackSize, 262144);
assert.strictEqual(metaBig.memSize - metaDefault.memSize, 262144 - 65536);

// The unit still loads and runs through the process loader.
const out = [];
const proc = createProcess({
  readModule: () => undefined,
  io: { out: (t) => out.push(t), err: (t) => out.push(t) },
});
const bytes = readFileSync(join(dir, 'main-stack.wasm'));
const result = await proc.runMainModule(bytes, { path: '/main-stack.wasm' });
assert.strictEqual(result.exitCode, 0);
assert.ok(out.join('').includes('STACKSIZE-MAIN: PASS'));
console.log('dylink stack-size assertions passed');
console.log('STACK SIZE ASSERTIONS PASSED');
