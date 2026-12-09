// Example 01 - the API style: compile C inside Node.js and run
// it in this process. The C program (digest.c) links two of the
// bundled default libraries, PCRE2 and mbedTLS crypto.
//
//   node run.js               compile and run
//   node run.js --compile-only  compile and link, do not run
const fs = require('node:fs');
const path = require('node:path');

// The package root: two levels up when this file sits in the
// installed package's examples/ tree; TINYC_PKG overrides it.
const tcc = require(process.env.TINYC_PKG || path.join(__dirname, '..', '..'));

const source = fs.readFileSync(path.join(__dirname, 'digest.c'), 'utf8');

const s = new tcc.State();
s.compileString(source);
// Static archives are loaded when they are added, and their
// members are selected by the undefined symbols the compile
// produced - so libraries are added after the source, the
// same order as source files before -l on the command line.
s.addLibrary('pcre2');
s.addLibrary('mbedcrypto');
if (process.argv.includes('--compile-only')) {
  s.relocate();
  console.log('compiled and linked in-process: ok');
} else {
  const status = s.run([], 'in-process');
  console.log(`guest main() exited: kind=${status.kind} exitCode=${status.exitCode}`);
}
s.close();
