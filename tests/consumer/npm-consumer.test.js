'use strict';
/*
 * npm consumer test: runs against the INSTALLED tinyc package, never
 * the repository sources. Usage (in a clean directory):
 *
 *   npm install <tinyc tarball> <native subpackage tarball>
 *   node npm-consumer.test.js
 *
 * Exercises the package's public API only: the CLI entry points with
 * captured IO, compile + run of a hello program through the CLI, and
 * the fine-grained State API compiling and calling a function in
 * process. Any assertion failure exits non-zero.
 */
const assert = require('node:assert');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { execFileSync } = require('node:child_process');

const tinyc = require('@xnetx/tinyc');

let passed = 0;
function ok(name, fn) {
  fn();
  passed++;
  console.log('PASS:', name);
}

const isWindows = process.platform === 'win32';
const exeName = isWindows ? 'hello.exe' : 'hello';

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'tinyc-consumer-'));
try {
  ok('runCliCapture --version reports the TCC version', () => {
    const [code, out] = tinyc.runCliCapture(['--version']);
    assert.strictEqual(code, 0, out.toString());
    assert.match(String(out), /tcc version/);
  });

  ok('CLI compiles hello.c and the product runs with expected output', () => {
    const src = path.join(tmp, 'hello.c');
    fs.writeFileSync(src, '#include <stdio.h>\nint main(void) { printf("hello from tinyc\\n"); return 0; }\n');
    const exe = path.join(tmp, exeName);
    const [code, cap] = tinyc.runCliCapture([src, '-o', exe]);
    assert.strictEqual(code, 0, cap.toString());
    const out = execFileSync(exe, [], { encoding: 'utf8' });
    // The product is a native executable: on Windows its printf emits
    // CRLF (CRT text mode, the same as MSVC-produced programs), so
    // compare the content exactly, modulo line endings only.
    assert.strictEqual(out.replace(/\r\n/g, '\n'), 'hello from tinyc\n');
  });

  ok('State API compiles a function and calls it in process', () => {
    const s = new tinyc.State();
    try {
      s.compileString('int add(int a, int b) { return a + b; }');
      const add = s.function('add', 'int', ['int', 'int']);
      assert.strictEqual(add(19, 23), 42);
    } finally {
      s.close();
    }
  });

  ok('compile error surfaces as TinyCError naming the problem', () => {
    const s = new tinyc.State();
    try {
      assert.throws(() => s.compileString('int broken( {'), tinyc.TinyCError);
    } finally {
      s.close();
    }
  });

  if (process.platform === 'darwin') {
    ok('loaded dylib exports tcc_run_mode (dyld_info on the file koffi loads)', () => {
      // The file koffi actually loads is the extracted dylib, not
      // the dual: re-derive it exactly the way the package does at
      // load time, then ask dyld_info what that file exports. A
      // stale package (e.g. a registry build predating tcc_run_mode)
      // fails here with the file named, instead of surfacing later
      // as an uninformative koffi symbol error.
      const { extractEmbeddedDylibDetailed } = require('@xnetx/tinyc/darwin-dylib');
      const d = extractEmbeddedDylibDetailed(tinyc.nativePath());
      const loaded = d.path || tinyc.nativePath();
      console.log(`  dylib: ${loaded} (${d.extracted ? 'extracted dylib' : 'fallback to dual'}: ${d.reason})`);
      let exportsOut;
      try {
        exportsOut = execFileSync('dyld_info', ['-exports', loaded], { encoding: 'utf8' });
      } catch (e) {
        assert.fail(`dyld_info -exports failed on the loaded file ${loaded}: ${e.message}`);
      }
      for (const sym of ['_tcc_run_mode', '_tcc_relocate']) {
        console.log(`  dyld_info exports ${sym}: ${exportsOut.includes(sym)}`);
        assert.ok(exportsOut.includes(sym),
          `loaded file ${loaded} does not export ${sym}`);
      }
    });
  }

  ok('State.run reports the exit code in both modes', () => {
    const s = new tinyc.State();
    try {
      s.compileString('int main(void) { return 7; }');
      assert.deepStrictEqual(s.run(), { kind: 'exited', exitCode: 7 });
    } finally {
      s.close();
    }
    const s2 = new tinyc.State();
    try {
      s2.compileString('int main(void) { return 42; }');
      assert.deepStrictEqual(s2.run([], 'subprocess'),
        { kind: 'exited', exitCode: 42 });
    } finally {
      s2.close();
    }
  });

  ok('State.run subprocess with a registered host symbol', () => {
    // Registering a host symbol is what routes a Windows
    // subprocess run through mirror transfer. The registered
    // address here is a koffi callback trampoline, which lives
    // outside every loaded module, so on Windows the transfer
    // refuses it by name (TinyCError) instead of running - it
    // must never surface as a child that died on its command
    // line. On POSIX the child is a fork of this process: the
    // registration is inherited, but a JS callback cannot run
    // there (the forked copy has no working V8), so the child
    // dies on the call and the run reports it as signaled while
    // this process stays alive - which the rest of this file
    // running at all goes on to prove.
    const s = new tinyc.State();
    try {
      s.addSymbol('host_triple', (a) => a * 3, 'int', ['int']);
      s.compileString('extern int host_triple(int);\n' +
        'int main(void) { return host_triple(14); }');
      if (process.platform === 'win32') {
        assert.throws(() => s.run([], 'subprocess'), /mirror transfer/);
        return;
      }
      assert.strictEqual(s.run([], 'subprocess').kind, 'signaled');
    } finally {
      s.close();
    }
  });

  if (process.platform !== 'win32') {
    ok('State.run subprocess reports a crash as a signal', () => {
      const s = new tinyc.State();
      try {
        s.compileString('int main(void) { *(volatile int*)0 = 1; return 0; }');
        const status = s.run([], 'subprocess');
        assert.strictEqual(status.kind, 'signaled');
        assert.strictEqual(status.signal, 11);
      } finally {
        s.close();
      }
    });
  }

  ok('image loader loads and runs a compiled image', () => {
    // Each native sub-step prints before it runs: a host process
    // killed inside native code dies without a JS stack or an
    // assertion line, so the last progress line is the only record
    // of which sub-step killed it (CI run 46494039752, windows
    // step 23: exit 127 with no output past the previous check).
    // On macOS the guest below is a Mach-O dylib (-shared on a
    // Mach-O host), and the loader only accepts ELF images on ELF
    // hosts and PE images on Windows - so on darwin the load is
    // expected to fail with that rejection, not to run.
    const src = path.join(tmp, 'guest.c');
    const img = path.join(tmp, 'guest');
    fs.writeFileSync(src, 'int main(void) { return 42; }\n');
    const args = process.platform === 'win32'
      ? [src, '-o', img] : ['-shared', src, '-o', img];
    console.log('  image: compile guest');
    const [code, out] = tinyc.runCliCapture(args);
    assert.strictEqual(code, 0, out.toString());
    console.log('  image: loadImage (file)');
    if (process.platform === 'darwin') {
      assert.throws(() => tinyc.loadImage(img), /Mach-O images are not supported/);
      console.log('  image: loadImageMemory (rejected, darwin)');
      assert.throws(() => tinyc.loadImageMemory(fs.readFileSync(img), 'guest'),
        /Mach-O images are not supported/);
      return;
    }
    const image = tinyc.loadImage(img);
    try {
      console.log('  image: run in-process');
      assert.deepStrictEqual(image.run(),
        { kind: 'exited', exitCode: 42 });
      console.log('  image: run subprocess');
      assert.deepStrictEqual(image.run([], 'subprocess'),
        { kind: 'exited', exitCode: 42 });
    } finally {
      image.close();
    }
    console.log('  image: loadImageMemory + run in-process');
    const fromMemory = tinyc.loadImageMemory(fs.readFileSync(img), 'guest');
    try {
      assert.deepStrictEqual(fromMemory.run(),
        { kind: 'exited', exitCode: 42 });
    } finally {
      fromMemory.close();
    }
  });
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}

console.log(`NPM CONSUMER TEST: ${passed} checks PASS`);
