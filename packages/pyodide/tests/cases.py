"""Shared test cases for tinyc_web, run by both harnesses:
run_node.mjs (Node worker, sync tier) and run_page.mjs (Chromium
page main thread, async tier). Cases are written against an aw()
helper that awaits a value only when it is a coroutine, so the
same case list drives the tier whose methods are synchronous and
the tier whose methods are coroutines.
"""
import inspect
import json
import os

import js

import tinyc_web
from tinyc_web import IO, State, TinyCError

RESULTS = []


def check(name, cond):
    RESULTS.append((name, bool(cond)))
    print(("PASS" if cond else "FAIL"), name, flush=True)


async def aw(value):
    if inspect.iscoroutine(value):
        return await value
    return value


async def run_all():
    expected_tier = getattr(js, "__TINYC_WEB_TEST_TIER__", None)
    check("tier is sync or async", tinyc_web.tier() in ("sync", "async"))
    if expected_tier:
        check("tier matches the harness", tinyc_web.tier() == expected_tier)
    check("default target is bundled",
          tinyc_web.target_triple() in tinyc_web.bundled_targets())

    # compileString -> call the compiled function, check its value
    s = State()
    try:
        await aw(s.compile_string(
            "int add(int a, int b) { return a + b; }"))
        add = await aw(s.function("add"))
        check("compileString + add(19, 23) == 42",
              await aw(add(19, 23)) == 42)
    finally:
        s.close()

    # State.run executes main and returns its exit code
    s = State()
    try:
        await aw(s.compile_string("int main(void) { return 7; }"))
        check("State.run main() == 7", await aw(s.run()) == 7)
    finally:
        s.close()

    # a compile error raises TinyCError carrying the diagnostics
    s = State()
    try:
        await aw(s.compile_string("int broken( {"))
        check("bad source raises TinyCError", False)
    except TinyCError as e:
        check("bad source raises TinyCError",
              "error" in str(e) or any("error" in x for x in s.errors))
    finally:
        s.close()

    # run_cli: version through a merged capture buffer
    code, out = await aw(tinyc_web.run_cli_capture(["--version"]))
    check("run_cli_capture --version",
          code == 0 and b"tcc version" in out)

    # run_cli: -E output is captured by the capture IO
    with open("/work_pp.c", "w") as f:
        f.write("#define VAL 4242\nint x = VAL;\n")
    code, out = await aw(tinyc_web.run_cli_capture(["-E", "/work_pp.c"]))
    check("run_cli_capture -E expands macros",
          code == 0 and b"int x = 4242;" in out)

    # run_cli -run: the program runs in the host, its printf reaches
    # the capture IO and its return value is the exit code
    with open("/work_hello.c", "w") as f:
        f.write("int printf(const char *fmt, ...);\n"
                "int main(void) { printf(\"hi-pyodide\\n\"); return 3; }\n")
    code, out = await aw(tinyc_web.run_cli_capture(
        ["-run", "/work_hello.c"]))
    check("run_cli -run returns 3 and prints",
          code == 3 and b"hi-pyodide" in out)

    # IO.callback receives compiler output as bytes
    chunks = []
    io = IO.callback(out=chunks.append, err=chunks.append)
    code = await aw(tinyc_web.run_cli(["--version"], io=io))
    io.close()
    check("IO.callback receives --version output",
          code == 0 and b"tcc version" in b"".join(chunks))

    # per-state IO: the buffer receives the state's own run output
    buf = IO.buffer()
    s = State(io=buf)
    try:
        await aw(s.compile_string(
            "int printf(const char *fmt, ...);\n"
            "int main(void) { printf(\"state-io\\n\"); return 0; }"))
        check("state run with IO returns 0", await aw(s.run()) == 0)
    finally:
        s.close()
    check("state IO buffer captured run output",
          b"state-io" in buf.out)
    buf.close()

    # a file compiled through the virtual FS
    with open("/work_vfs.c", "w") as f:
        f.write("int getv(void) { return 1234; }\n")
    s = State()
    try:
        await aw(s.compile_file("/work_vfs.c"))
        getv = await aw(s.function("getv"))
        check("compile_file via VFS, getv() == 1234",
              await aw(getv()) == 1234)
    finally:
        s.close()

    # define_symbol reaches the compiled code
    s = State()
    try:
        await aw(s.define_symbol("MAGIC", "123"))
        await aw(s.compile_string("int magic(void) { return MAGIC; }"))
        magic = await aw(s.function("magic"))
        check("define_symbol MAGIC == 123", await aw(magic()) == 123)
    finally:
        s.close()

    # output_file writes the product back to the Python
    # filesystem in the one form a product leaves the package:
    # the runnable JS bundle
    s = State(output_type=tinyc_web.TCC_OUTPUT_EXE)
    try:
        await aw(s.compile_string("int xf(void) { return 1; }"))
        await aw(s.output_file("/work_x.wasm"))
    finally:
        s.close()
    with open("/work_x.wasm", "rb") as f:
        head = f.read()
    check("output_file product leaves as the runnable JS bundle",
          b"TinycProduct.register(" in head
          and not head.startswith(b"\x00asm"))

    # export_runnable_js: a compiled product leaves as a single
    # runnable JS file, carrying the TinycProduct registration
    with open("/work_runnable.c", "w") as f:
        f.write("#include <stdio.h>\n"
                "int main(void) { printf(\"hi-runnable\\n\"); return 0; }\n")
    code = await aw(tinyc_web.run_cli(
        ["/work_runnable.c", "-o", "/work_runnable.tinyc.js"]))
    check("run_cli compiles the runnable case", code == 0)
    text = await aw(tinyc_web.export_runnable_js(
        "/work_runnable.tinyc.js"))
    check("export_runnable_js returns the product form",
          isinstance(text, str)
          and "TinycProduct.register(" in text
          and '"name":"work_runnable"' in text)

    # The two-level chain, in the dlopen form and the linked
    # form: a user side library that links a default library
    # (-lmbedcrypto) carries that library's code inside its own
    # body, and leaves as a complete side module file — its own
    # runtime and unit in one file, registered as a library.
    # A main product that reaches it, by dlopen or by its
    # needed list, embeds nothing for it: the side module file
    # is placed beside the product and loaded by name. The
    # guest sources are the test-product suite's own cases.
    with open("/libsidecrypto.c", "w") as f:
        f.write(
            "#include <mbedtls/sha256.h>\n"
            "\n"
            "void sidecrypto_sha256_abc(char *out_hex) {\n"
            "  unsigned char digest[32];\n"
            "  static const char hexd[] = \"0123456789abcdef\";\n"
            "  mbedtls_sha256((const unsigned char *)\"abc\", 3,"
            " digest, 0);\n"
            "  for (int i = 0; i < 32; i++) {\n"
            "    out_hex[2 * i] = hexd[digest[i] >> 4];\n"
            "    out_hex[2 * i + 1] = hexd[digest[i] & 15];\n"
            "  }\n"
            "  out_hex[64] = '\\0';\n"
            "}\n")
    with open("/dlchain.c", "w") as f:
        f.write(
            "#include <stdio.h>\n"
            "#include <string.h>\n"
            "#include <dlfcn.h>\n"
            "\n"
            "int main(void) {\n"
            "  void *h = dlopen(\"libsidecrypto\", RTLD_NOW);\n"
            "  if (!h) {\n"
            "    printf(\"dlopen failed: %s\\n\", dlerror());\n"
            "    return 1;\n"
            "  }\n"
            "  void (*digest_fn)(char *) =\n"
            "    (void (*)(char *))dlsym(h,"
            " \"sidecrypto_sha256_abc\");\n"
            "  if (!digest_fn) {\n"
            "    printf(\"dlsym failed: %s\\n\", dlerror());\n"
            "    return 1;\n"
            "  }\n"
            "  char hex[65];\n"
            "  digest_fn(hex);\n"
            "  printf(\"dlchain sha256: %s\\n\", hex);\n"
            "  return strcmp(hex,\n"
            "    \"ba7816bf8f01cfea414140de5dae2223b00361a396177a9"
            "cb410ff61f20015ad\")\n"
            "    == 0 ? 0 : 1;\n"
            "}\n")
    with open("/chaincrypto.c", "w") as f:
        f.write(
            "#include <stdio.h>\n"
            "#include <string.h>\n"
            "\n"
            "extern void sidecrypto_sha256_abc(char *out_hex);\n"
            "\n"
            "int main(void) {\n"
            "  char hex[65];\n"
            "  sidecrypto_sha256_abc(hex);\n"
            "  printf(\"chaincrypto sha256: %s\\n\", hex);\n"
            "  return strcmp(hex,\n"
            "    \"ba7816bf8f01cfea414140de5dae2223b00361a396177a9"
            "cb410ff61f20015ad\")\n"
            "    == 0 ? 0 : 1;\n"
            "}\n")

    def descriptor_of(product_text):
        start = product_text.rindex("TinycProduct.register(") \
            + len("TinycProduct.register(")
        return json.loads(product_text[start:product_text.rindex(");")])

    # the side library itself, built the builder's way: a DLL
    # state linking the crypto archive, written out as a unit
    # file. The library is added after the source compiles:
    # archive member selection reads the undefined symbols the
    # source has produced so far - the command line's
    # sources-before--l order rule, which the state API shares.
    s = State(output_type=tinyc_web.TCC_OUTPUT_DLL)
    try:
        await aw(s.add_sysinclude_path("/sysroot/include"))
        await aw(s.add_library_path("/sysroot/lib"))
        await aw(s.compile_file("/libsidecrypto.c"))
        await aw(s.add_library("mbedcrypto"))
        side_rc = await aw(s.output_file("/libsidecrypto.tinyc.js"))
    finally:
        s.close()
    check("sidecrypto side library compiles", side_rc == 0)
    # output_file wrote the library back to the Python
    # filesystem in its finished form — the complete side
    # module file, registered as a library.
    with open("/libsidecrypto.tinyc.js", encoding="utf-8") as f:
        side_written = f.read()
    check("output_file side library leaves as the complete "
          "side module file",
          "TinycProduct.register(" in side_written
          and '"dll":true' in side_written
          and '"exe":false' in side_written)
    # The case reads the library's raw unit through the
    # instance's raw read (the package's internal one) to
    # inspect the manifest.
    _inst = tinyc_web._boot.instance()
    _raw_read = getattr(_inst, "_exportFileRaw", None)
    _data = _raw_read("/libsidecrypto.tinyc.js") \
        if _raw_read is not None \
        else _inst.exportFile("/libsidecrypto.tinyc.js")
    side_unit = bytes(
        _data.to_py() if hasattr(_data, "to_py") else _data)
    side_manifest = json.loads(side_unit.decode()[
        side_unit.index(b"{"):side_unit.rindex(b"}") + 1])
    check("sidecrypto side library defines mbedtls_sha256",
          "mbedtls_sha256" in
          [e["name"] for e in side_manifest["exports"]])

    # The library's own export: a complete side module file
    # with the dll attribute and no exe attribute, carrying
    # its own runtime units and declaring no user peers.
    side_text = await aw(tinyc_web.export_runnable_js(
        "/libsidecrypto.tinyc.js"))
    side_desc = descriptor_of(side_text)
    check("side library export is a library product file",
          side_desc.get("dll") is True
          and side_desc.get("exe") is False
          and side_desc["needed"] == []
          and "libsidecrypto.tinyc.js" not in side_desc["bundled"])

    # dlopen form: no needed list records the library, and the
    # export neither declares nor embeds it — the product
    # declares nothing, and the library stays a file of its
    # own beside it. There is no side_modules argument: the
    # facade no longer takes one.
    code = await aw(tinyc_web.run_cli(
        ["/dlchain.c", "-o", "/dlchain.tinyc.js"]))
    check("run_cli compiles the dlchain case", code == 0)
    text = await aw(tinyc_web.export_runnable_js(
        "/dlchain.tinyc.js"))
    desc = descriptor_of(text)
    check("dlchain export declares and embeds no side module",
          desc["needed"] == []
          and "libsidecrypto.tinyc.js" not in desc["bundled"])
    try:
        await aw(tinyc_web.export_runnable_js(
            "/dlchain.tinyc.js",
            side_modules=["libsidecrypto.tinyc.js"]))
        check("export_runnable_js takes no side_modules argument",
              False)
    except TypeError as e:
        check("export_runnable_js takes no side_modules argument",
              "side_modules" in str(e))

    # linked form: the product links the library through its
    # import-library stub, so its needed list names it; the
    # export declares the name and embeds nothing for it
    syms = [e["name"] for e in side_manifest["exports"]
            if e["kind"] in (0, 1)]
    implib = ("TINYC-IMPLIB-1\nunit libsidecrypto\n"
              + "".join(f"sym {name}\n" for name in syms)).encode()
    header = ("__tinyc_implib__".ljust(16) + "0".ljust(12)
              + "0".ljust(6) + "0".ljust(6) + "100644".ljust(8)
              + str(len(implib)).ljust(10) + "`\n").encode()
    os.makedirs("/chainlib", exist_ok=True)
    with open("/chainlib/libsidecrypto.a", "wb") as f:
        f.write(b"!<arch>\n" + header + implib
                + (b"\n" if len(implib) % 2 else b""))
    code = await aw(tinyc_web.run_cli(
        ["/chaincrypto.c", "/chainlib/libsidecrypto.a",
         "-o", "/chaincrypto.tinyc.js"]))
    check("run_cli compiles the chaincrypto case", code == 0)
    text = await aw(tinyc_web.export_runnable_js(
        "/chaincrypto.tinyc.js"))
    desc = descriptor_of(text)
    check("chaincrypto export declares the library it links "
          "and embeds nothing for it",
          desc["needed"] == ["libsidecrypto"]
          and "libsidecrypto.tinyc.js" not in desc["bundled"])

    failed = [name for name, ok in RESULTS if not ok]
    print(f"CASES DONE {len(RESULTS) - len(failed)}/{len(RESULTS)}",
          flush=True)
    return {"total": len(RESULTS), "failed": failed}


def entry_sync():
    """Sync-tier entry: the harness calls this through
    callPromising, and run_sync drives the case list."""
    import traceback

    from pyodide.ffi import run_sync

    async def guarded():
        try:
            return await run_all()
        except BaseException:
            traceback.print_exc()
            raise

    return run_sync(guarded())

