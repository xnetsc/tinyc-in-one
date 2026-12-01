// Dylink multi-unit same-name statics regression: compile the
// two-unit side module and the main module with the freshly built
// wasm32-tcc, load them through the packages/browser process
// loader, and require the guest checks (each unit calling its own
// static inline helper, directly and through an initialised
// function pointer) to pass end to end.
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..');
const tcc = join(root, 'build-src', 'wasm32-tcc');
const inc = join(root, '..', 'vendor-tinycc', 'include');
const winc = join(root, 'include');
const dir = mkdtempSync(join(tmpdir(), 'dysi-'));
const build = (args) => execFileSync(tcc, args, { stdio: 'inherit' });

build(['-nostdlib', '-shared', '-o', join(dir, 'libsi.wasm'),
       join(here, 'test-static-inline-side-a.c'),
       join(here, 'test-static-inline-side-b.c')]);
build(['-nostdlib', '-I', winc, '-I', inc, '-o', join(dir, 'mainsi.wasm'),
       join(here, 'test-static-inline-dymain.c')]);

const { createProcess } = await import(
  join(root, '..', 'packages', 'browser', 'index.mjs'));
const readModule = (canonical) => {
  const name = canonical.replace('/sysroot/', '');
  const p = join(dir, name);
  return existsSync(p) ? readFileSync(p) : undefined;
};
const out = [];
const proc = createProcess({
  readModule,
  io: { out: (t) => out.push(t), err: (t) => out.push(t) },
});
const bytes = readFileSync(join(dir, 'mainsi.wasm'));
const result = proc.runMainModule(bytes, { path: '/mainsi.wasm' });
const text = out.join('');
console.log(text);
assert.strictEqual(result.exitCode, 0);
assert.ok(text.includes('DYSI-RESULT: PASS'));
console.log('DYLINK STATIC INLINE ASSERTIONS PASSED');
