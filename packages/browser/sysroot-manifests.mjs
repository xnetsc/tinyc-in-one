// The sysroot manifest registry: every target's sysroot
// manifest (sysroot-manifests/<target>.json), statically
// imported so the data is part of the module graph and
// loadSysrootManifest never fetches JSON at runtime.
//
// A manifest is the file index of one target's sysroot —
// the include files and library files the compiler stages
// into an instance's virtual filesystem (see loadSysroot in
// index.mjs). It is compiler-side data: the only readers are
// index.mjs's compiler load paths and its re-export of the
// default target's manifest. The runnable product runtime
// (product-entry.mjs / product-entry-light.mjs /
// thread-worker-entry.mjs, bundled by
// build-product-runtime.mjs) reaches none of those paths —
// a product runs compiled bytes; it does not stage a
// sysroot, resolve includes or search libraries — so the
// bundler leaves this module, and the manifest data with
// it, out of every product file.

import manifestWasm32Wasi from './sysroot-manifests/wasm32-wasi.json' with { type: 'json' };
import manifestX86_64LinuxGnu from './sysroot-manifests/x86_64-linux-gnu.json' with { type: 'json' };
import manifestAarch64LinuxGnu from './sysroot-manifests/aarch64-linux-gnu.json' with { type: 'json' };
import manifestRiscv64LinuxGnu from './sysroot-manifests/riscv64-linux-gnu.json' with { type: 'json' };
import manifestX86_64Windows from './sysroot-manifests/x86_64-windows.json' with { type: 'json' };
import manifestAarch64LinuxAndroid from './sysroot-manifests/aarch64-linux-android.json' with { type: 'json' };
import manifestX86_64LinuxAndroid from './sysroot-manifests/x86_64-linux-android.json' with { type: 'json' };
import manifestArm64AppleDarwin from './sysroot-manifests/arm64-apple-darwin.json' with { type: 'json' };
import manifestX86_64AppleDarwin from './sysroot-manifests/x86_64-apple-darwin.json' with { type: 'json' };
import manifestX86_64None from './sysroot-manifests/x86_64-none.json' with { type: 'json' };
import manifestAarch64None from './sysroot-manifests/aarch64-none.json' with { type: 'json' };
import manifestRiscv64None from './sysroot-manifests/riscv64-none.json' with { type: 'json' };

/** The default target's sysroot manifest (sysroot-manifests/wasm32-wasi.json). */
export const sysrootManifest = manifestWasm32Wasi;

const SYSROOT_MANIFESTS = Object.freeze({
  'wasm32-wasi': manifestWasm32Wasi,
  'x86_64-linux-gnu': manifestX86_64LinuxGnu,
  'aarch64-linux-gnu': manifestAarch64LinuxGnu,
  'riscv64-linux-gnu': manifestRiscv64LinuxGnu,
  'x86_64-windows': manifestX86_64Windows,
  'aarch64-linux-android': manifestAarch64LinuxAndroid,
  'x86_64-linux-android': manifestX86_64LinuxAndroid,
  'arm64-apple-darwin': manifestArm64AppleDarwin,
  'x86_64-apple-darwin': manifestX86_64AppleDarwin,
  'x86_64-none': manifestX86_64None,
  'aarch64-none': manifestAarch64None,
  'riscv64-none': manifestRiscv64None,
});

/** The sysroot manifest registered for one target, or
 *  undefined when the target has none. */
export function sysrootManifestForTarget(target) {
  return SYSROOT_MANIFESTS[target];
}
