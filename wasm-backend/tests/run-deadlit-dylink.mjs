// Dead-branch literal regression: a TU with no static functions
// whose string literals are referenced only from compile-time-dead
// branches.  Those references must not turn into GOT imports in
// either output form (no module can define an anonymous GOT
// symbol, so the loader would reject the unit eagerly), and the
// guest must run with its live literals byte-exact.
//
// The loadable leg builds the TU with -shared (a dylink side
// module, flavor 2) and runs it through a driver main module that
// dlopens it; the direct leg builds it with the default output
// type (a dylink main module, flavor 1, carrying the exe
// attribute) and runs main() on the decoded body instantiated
// with the dylink host environment.
import { execFileSync } from 'node:child_process';
import { existsSync, mkdtempSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert';
import { parseUnit, instantiateUnit } from './unit-run.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..');
const tcc = join(root, 'build-src', 'wasm32-tcc');
const winc = join(root, 'include');
const inc = join(root, '..', 'vendor-tinycc', 'include');
const dir = mkdtempSync(join(tmpdir(), 'deadlit-'));
const build = (args) => execFileSync(tcc, args, { stdio: 'inherit' });

build(['-nostdlib', '-I', winc, '-I', inc, '-shared',
       '-o', join(dir, 'libdeadlit.wasm'),
       join(here, 'test-deadlit.c')]);
build(['-nostdlib', '-I', winc, '-I', inc,
       '-o', join(dir, 'deadlit-driver.wasm'),
       join(here, 'test-deadlit-driver.c')]);
build(['-nostdlib', '-I', winc, '-I', inc, '-o', join(dir, 'deadlit.wasm'),
       join(here, 'test-deadlit.c')]);

const gotImports = (unit) => WebAssembly.Module.imports(unit.module)
  .filter((i) => i.module.startsWith('GOT'))
  .map((i) => `${i.module}.${i.name}`);

const side = parseUnit(readFileSync(join(dir, 'libdeadlit.wasm')));
assert.strictEqual(side.meta.flavor, 2, 'side unit is flavor 2');
assert.strictEqual(side.meta.dll, 1, 'side unit carries the dll attribute');
assert.deepStrictEqual(gotImports(side), []);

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
const bytes = readFileSync(join(dir, 'deadlit-driver.wasm'));
const result = proc.runMainModule(bytes, { path: '/deadlit-driver.wasm' });
const text = out.join('');
console.log(text);
assert.strictEqual(result.exitCode, 0);
assert.ok(text.includes('DEADLIT-RESULT: PASS'));

/* The direct leg: the default-form unit's body, instantiated
   with the dylink host environment; main's return value is the
   verdict.  The guest's printf (fmt, vaPtr) and strcmp imports
   are served from the unit's memory. */
const mainUnit = parseUnit(readFileSync(join(dir, 'deadlit.wasm')));
assert.strictEqual(mainUnit.meta.flavor, 1, 'main unit is flavor 1');
assert.strictEqual(mainUnit.meta.exe, 1, 'main unit carries the exe attribute');
assert.deepStrictEqual(mainUnit.meta.needed, [], 'main unit needs no other unit');
assert.deepStrictEqual(gotImports(mainUnit), []);

let directOut = '';
const direct = instantiateUnit(mainUnit, {
  extraEnv: ({ memory }) => {
    const u8 = () => new Uint8Array(memory.buffer);
    const readStr = (ptr) => {
      let s = '';
      const a = u8();
      while (a[ptr]) s += String.fromCharCode(a[ptr++]);
      return s;
    };
    return {
      printf(fmt, va) {
        const f = readStr(fmt);
        let cur = va;
        let s = '';
        for (let i = 0; i < f.length; i++) {
          if (f[i] !== '%') { s += f[i]; continue; }
          i++;
          if (f[i] === 'd' || f[i] === 'i') {
            cur = (cur + 3) & ~3;
            s += new DataView(memory.buffer).getInt32(cur, true).toString();
            cur += 4;
          } else if (f[i] === 's') {
            cur = (cur + 3) & ~3;
            s += readStr(new DataView(memory.buffer).getInt32(cur, true));
            cur += 4;
          } else if (f[i] === '%') { s += '%'; }
        }
        directOut += s;
        return s.length;
      },
      strcmp(a, b) {
        const m = u8();
        while (m[a] && m[a] === m[b]) { a++; b++; }
        return m[a] - m[b];
      },
    };
  },
});
const sa = direct.exports.main(0, 0);
console.log(directOut);
assert.strictEqual(sa, 0);
assert.ok(directOut.includes('DEADLIT-RESULT: PASS'));
console.log('DYLINK DEADLIT ASSERTIONS PASSED');
