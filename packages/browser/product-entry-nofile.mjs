// The runnable JS product form, no-file binding: the product
// runtime text for a product whose reachable surface holds no
// file reference — the same runtime as the full binding (the
// same process machinery, the same TinycProduct surface, the
// same semantics for everything the product can reach), with
// the guest file machinery not wired in: no stdio file layer,
// no WASI fd layer, no shared file resolution rides in this
// text, because nothing in the product can call them.
// build-product-runtime.mjs bundles this entry into the
// envelope's `runtimeNoFile` text; Tinyc.exportRunnableJs
// composes a product with it on that basis (see
// runnableProductUnits in index.mjs). The runtime's
// implementation is product-core.mjs, bound here to
// createProcess. See product-core.mjs's header for the form's
// rules.

import { createProcess } from './runtime-core.mjs';
import { createProductRuntime } from './product-core.mjs';

const runtime = createProductRuntime({ createProcess });

export const {
  register, registerThreadWorker, info, run, getLastRunTier,
  dlopen, dlsym, dlclose, dlerror,
} = runtime;
