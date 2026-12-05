// The runnable JS product form, full binding: the product
// runtime text with the guest file machinery wired in — the
// stdio file layer, the WASI fd layer and the shared file
// resolution ride with the process machinery, so a product
// composed with this text serves every file surface its
// modules reach for. build-product-runtime.mjs bundles this
// entry into the envelope's `runtime` text; the runtime's
// implementation is product-core.mjs, bound here to
// createProcess. See product-core.mjs's header for the form's
// rules.

import { createProcess } from './runtime-core.mjs';
import { createProductRuntime } from './product-core.mjs';
import {
  createFileShims, withFileResolution,
} from './runtime-shims-files.mjs';
import { createWasiFileLayer } from './wasi-fd-layer.mjs';

const runtime = createProductRuntime({
  createProcess,
  fileLayerFactory: createWasiFileLayer,
  fileShimsFactory: createFileShims,
  fileSystemResolver: withFileResolution,
});

export const {
  register, registerThreadWorker, info, run, getLastRunTier,
  dlopen, dlsym, dlclose, dlerror,
} = runtime;
