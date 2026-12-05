// The runnable JS product form, standalone binding: the
// product runtime text for products that reach for none of
// the process machinery — no declared side modules, and no
// import only a process serves. build-product-runtime.mjs
// bundles this entry into the envelope's `runtimeLight`
// text; Tinyc.exportRunnableJs composes a product with it
// on that basis (see runnableProductUnits in index.mjs).
// The runtime's implementation is product-core.mjs, bound
// here to the standalone run path; this bundle carries no
// process group. See product-core.mjs's header for the
// form's rules.

import { runStandaloneProduct } from './runtime-core.mjs';
import { createProductRuntime } from './product-core.mjs';

const runtime = createProductRuntime({ runStandalone: runStandaloneProduct });

export const {
  register, registerThreadWorker, info, run, getLastRunTier,
  dlopen, dlsym, dlclose, dlerror,
} = runtime;
