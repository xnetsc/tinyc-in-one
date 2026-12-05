// The thread-worker endpoint of the runnable JS product form.
//
// A threaded process on the real tier boots every guest thread
// in a module worker whose first message is the thread boot
// (threads design §5.1) — the same endpoint the package's
// worker.mjs serves when a process names that file as its
// worker URL. A single-file product cannot name a package
// file, so the product runtime carries this entry's bundle as
// text (build-product-runtime.mjs places it in the product
// runtime envelope beside the runtime itself) and spawns it
// through a Blob URL: the product brings its real-tier worker
// with it, inside the same file as everything else it needs.
//
// Once booted, the worker never returns to any other duty;
// every later exchange with the coordinator travels over the
// shared-memory control block and the worker's own messages
// (io, faults, the main thread's return), exactly as in the
// package form. A message that is not a thread boot is not
// this endpoint's business and is ignored.

import {
  manifestToLibrary, libraryFromBytes, parseImportTypes,
  makeWrapperFunction, createWasiShim, createShimContext,
  canonicalModulePath, libraryNameForms, evaluateJsModule,
} from './runtime-core.mjs';
import { startThreadWorker } from './threads.mjs';
import { createFileShims } from './runtime-shims-files.mjs';

let threadMode = false;

self.addEventListener('message', (ev) => {
  if (ev.data && ev.data.type === 'tinyc-thread-boot') {
    threadMode = true;
    startThreadWorker(ev.data, {
      manifestToLibrary, libraryFromBytes, parseImportTypes,
      makeWrapperFunction, createWasiShim, createShimContext,
      canonicalModulePath, libraryNameForms, evaluateJsModule,
      fileShimsFactory: createFileShims,
    }, self);
    return;
  }
  if (threadMode) return;
});
