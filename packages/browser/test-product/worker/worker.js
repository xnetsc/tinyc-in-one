// Worker case: the product file loads with importScripts and
// runs in the worker; its stdio is forwarded to the page as
// messages. Placed beside hello.js by build-products.mjs.
importScripts('./hello.js');

TinycProduct.run({
  io: {
    out: (text) => postMessage(text),
    err: (text) => postMessage(text),
  },
}).then(
  (code) => postMessage(`worker exit: ${code}`),
  (err) => postMessage(`worker run failed: ${err.message}`));
