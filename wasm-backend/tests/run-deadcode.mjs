// Expression-level dead code regression: side effects in the
// dead arm of a constant-folded &&, || or ?: must not execute.
// The guest counts them and calls the imported exit(3) from a
// dead arm; it must run to its PASS line with exit code 0 in
// both legs - through the process loader, and directly on the
// decoded unit body instantiated with the dylink host
// environment.
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync } from 'node:fs';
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
const dir = mkdtempSync(join(tmpdir(), 'deadcode-'));
const build = (args) => execFileSync(tcc, args, { stdio: 'inherit' });

build(['-nostdlib', '-I', winc, '-I', inc,
       '-o', join(dir, 'deadcode-main.wasm'),
       join(here, 'test-deadcode.c')]);
build(['-nostdlib', '-I', winc, '-I', inc,
       '-o', join(dir, 'deadcode.wasm'),
       join(here, 'test-deadcode.c')]);

const { createProcess } = await import(
  join(root, '..', 'packages', 'browser', 'index.mjs'));

const out = [];
const proc = createProcess({
  io: { out: (t) => out.push(t), err: (t) => out.push(t) },
});
const result = proc.runMainModule(
  readFileSync(join(dir, 'deadcode-main.wasm')),
  { path: '/deadcode-main.wasm' });
const text = out.join('');
console.log(text);
assert.strictEqual(result.exitCode, 0);
assert.ok(text.includes('DEADCODE-RESULT: PASS'));

/* The direct leg: main's return value is the verdict (a distinct
   nonzero code per failed shape, 3 if the dead exit fires - the
   exit stub throws, so a fired dead arm fails this leg). */
let directOut = '';
const direct = instantiateUnit(
  parseUnit(readFileSync(join(dir, 'deadcode.wasm'))), {
    extraEnv: ({ memory }) => {
      const readStr = (ptr) => {
        let s = '';
        const a = new Uint8Array(memory.buffer);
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
            } else if (f[i] === '%') { s += '%'; }
          }
          directOut += s;
          return s.length;
        },
        exit(code) { throw new Error(`guest called exit(${code})`); },
      };
    },
  });
const sa = direct.exports.main(0, 0);
console.log(directOut);
assert.strictEqual(sa, 0);
assert.ok(directOut.includes('DEADCODE-RESULT: PASS'));
console.log('DEADCODE ASSERTIONS PASSED');
