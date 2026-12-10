#!/usr/bin/env node
/* Print the compiler path for a target triple, resolved through
 * the package's own resolution - the same resolution the API
 * uses, which fetches the target's components automatically on
 * first use (round 212: a base package carries only its own
 * host/target compiler; every other target's compiler is a
 * component in the per-user cache after the first fetch).
 *
 * Usage: node resolve-compiler.js <package-root> <target-triple>
 */
'use strict';
const path = require('node:path');

const pkg = process.argv[2];
const target = process.argv[3];
if (!pkg || !target) {
  console.error('usage: node resolve-compiler.js <package-root> <target-triple>');
  process.exit(2);
}
process.env.TINYC_TARGET_TRIPLE = target;
const tinyc = require(path.join(pkg, 'index.js'));
process.stdout.write(tinyc.nativePath() + '\n');
