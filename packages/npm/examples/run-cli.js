#!/usr/bin/env node
/* Compile through the package's command-line entry (runCli)
 * instead of invoking the bare compiler binary.
 *
 * Usage: node run-cli.js <package-root> <target-triple> -- <tcc args...>
 * Exits with the compiler's exit code.
 *
 * The difference from the bare binary is the point of this
 * helper: runCli goes through the package API, so the on-demand
 * components are fetched automatically on first use (round
 * 212) — including the service image that a flat program
 * referencing the service surface needs beside its output
 * (round 213): the API registers the service image provider
 * with the compiler, and the image is downloaded, verified and
 * placed exactly when the link forms the deployment unit. The
 * bare binary has no provider and, with the component
 * packaging, no image in its sysroot either, so it can only
 * name the missing image. (A build dist is self-contained —
 * its sysroot carries the image — and the bare binary inside
 * a dist needs no helper.)
 */
'use strict';
const path = require('node:path');

const pkg = process.argv[2];
const target = process.argv[3];
const sep = process.argv.indexOf('--');
if (!pkg || !target || sep < 0 || sep === process.argv.length - 1) {
  console.error('usage: node run-cli.js <package-root> <target-triple> -- <tcc args...>');
  process.exit(2);
}
process.env.TINYC_TARGET_TRIPLE = target;
const tinyc = require(path.join(pkg, 'index.js'));
process.exit(tinyc.runCli(process.argv.slice(sep + 1)));
