// The runnable JS product form, process binding: the
// product runtime text for products that reach for the
// process machinery. build-product-runtime.mjs bundles this
// entry into the envelope's `runtime` text; the runtime's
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
