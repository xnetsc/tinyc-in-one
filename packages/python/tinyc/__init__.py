"""tinyc - TinyC (TCC) embedded compiler for Python.

Two entry styles over one dual-form native file (executable + library):

- run_cli([...]) drives the exported tinyc_main with command-line
  arguments, exactly like running the tcc command.
- State wraps the libtcc tcc_* API for step-by-step control.

Output of the compiler itself goes through the TCCIO interface,
per state: a State carries its own IO (State.set_io), and run_cli's
IO is installed on the states the CLI main creates for that call.
With no IO installed it writes directly to the process's real
stdout/stderr, exactly like the command line.
"""
import ctypes
import hashlib
import json
import os
import platform
import struct
import sys
import tarfile
import tempfile
import urllib.request

__all__ = ["run_cli", "run_cli_capture", "State", "IO", "TinyCError",
           "native_path", "dist_dir", "host_triple", "target_triple",
           "resolve_native", "RunStatus", "RUN_IN_PROCESS",
           "RUN_SUBPROCESS", "Image", "load_image", "load_image_memory"]

# libtcc output types (libtcc.h)
TCC_OUTPUT_MEMORY = 1
TCC_OUTPUT_EXE = 2
TCC_OUTPUT_OBJ = 3
TCC_OUTPUT_DLL = 4
TCC_OUTPUT_PREPROCESS = 5

# run modes (libtcc.h): the program runs in this process, or in a
# child process whose termination status is reported.
RUN_IN_PROCESS = 0
RUN_SUBPROCESS = 1


class _TCCRunStatus(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_int), ("exit_code", ctypes.c_int),
                ("term_signal", ctypes.c_int)]


class RunStatus:
    """How a program run terminated.

    kind is "exited" (exit_code is the program's exit code) or
    "signaled" (signal is the signal that killed the program;
    subprocess runs on POSIX only - an in-process crash takes the
    host down instead of being reported).
    """

    def __init__(self, kind, exit_code=0, signal=0):
        self.kind = kind
        self.exit_code = exit_code
        self.signal = signal

    @classmethod
    def _from_c(cls, c):
        if c.kind == 1:
            return cls("signaled", signal=c.term_signal)
        return cls("exited", exit_code=c.exit_code)

    def __repr__(self):
        if self.kind == "signaled":
            return f"RunStatus(signaled, signal={self.signal})"
        return f"RunStatus(exited, exit_code={self.exit_code})"

    def __eq__(self, other):
        return (isinstance(other, RunStatus) and self.kind == other.kind
                and self.exit_code == other.exit_code
                and self.signal == other.signal)


def _run_mode_value(mode):
    if mode in (RUN_IN_PROCESS, "in-process", "in_process"):
        return RUN_IN_PROCESS
    if mode in (RUN_SUBPROCESS, "subprocess", "child"):
        return RUN_SUBPROCESS
    raise TinyCError(f"unknown run mode: {mode!r} "
                     "(use 'in-process' or 'subprocess')")


class TinyCError(Exception):
    """A compile or link step failed; message carries TCC's diagnostics."""


_MACHINE_32BIT = ("i386", "i486", "i586", "i686", "x86", "ia32",
                  "armv6l", "armv7l", "arm")


def _check_64bit_triple(triple, what="host"):
    arch = triple.split("-", 1)[0].lower()
    if arch in _MACHINE_32BIT or arch.startswith("armv"):
        raise TinyCError(
            f"tinyc: 32-bit {what}s are not supported ({what} triple: "
            f"{triple}); tinyc ships 64-bit binaries only")
    return triple


def host_triple():
    """Triple of the host this process runs on (OS x 64-bit CPU).

    Hosts are 64-bit only: a 32-bit host raises instead of falling
    back to some other platform's files. Override the detection with
    $TINYC_HOST_TRIPLE ($TINYC_TRIPLE accepted as an alias)."""
    env = os.environ.get("TINYC_HOST_TRIPLE") or os.environ.get("TINYC_TRIPLE")
    if env:
        return _check_64bit_triple(env)
    machine = platform.machine().lower()
    if machine in _MACHINE_32BIT:
        raise TinyCError(
            f"tinyc: 32-bit hosts are not supported (machine: {machine})")
    if sys.platform.startswith("linux"):
        if machine in ("x86_64", "amd64"):
            return "x86_64-linux-gnu"
        if machine in ("aarch64", "arm64"):
            return "aarch64-linux-gnu"
        if machine == "riscv64":
            return "riscv64-linux-gnu"
    elif sys.platform == "win32":
        if machine in ("amd64", "x86_64"):
            return "x86_64-w64-mingw32"
    elif sys.platform == "darwin":
        if machine == "arm64":
            return "arm64-apple-darwin"
        if machine in ("x86_64", "amd64"):
            return "x86_64-apple-darwin"
    raise TinyCError(
        f"tinyc: unsupported host platform {sys.platform}/{machine}")


def target_triple():
    """Triple the compiler generates code for. One TCC binary has one
    target; cross targets are parallel variants in the same package.
    Defaults to the host triple; override with $TINYC_TARGET_TRIPLE."""
    env = os.environ.get("TINYC_TARGET_TRIPLE")
    if env:
        return _check_64bit_triple(env, "target")
    return host_triple()


def _package_root():
    """Directory holding packaging-manifest.json for this package.
    Located with importlib.resources; $TINYC_DIST overrides it."""
    env = os.environ.get("TINYC_DIST")
    if env:
        return env
    try:
        from importlib.resources import files
        return str(files("tinyc"))
    except Exception:
        return os.path.dirname(os.path.abspath(__file__))


def _component_cache_root(version):
    """Per-user component cache root for one distribution version:
    $TINYC_COMPONENT_CACHE/<version>, else the OS cache base
    ($XDG_CACHE_HOME or ~/.cache on Linux, ~/Library/Caches on
    macOS, %LOCALAPPDATA% on Windows) under tinyc/<version>. The
    root holds the unified layout (natives/, sysroot/) plus
    downloads/ (component archives) and .components/ (markers)."""
    env = os.environ.get("TINYC_COMPONENT_CACHE")
    if env:
        return os.path.join(env, version)
    home = os.path.expanduser("~")
    if sys.platform == "darwin":
        base = os.path.join(home, "Library", "Caches")
    elif sys.platform == "win32":
        base = os.environ.get("LOCALAPPDATA") or os.path.join(
            home, "AppData", "Local")
    else:
        base = os.environ.get("XDG_CACHE_HOME") or os.path.join(
            home, ".cache")
    return os.path.join(base, "tinyc", version)


def _sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def _component_present(cache_root, item, payload_exists):
    """A component counts as present only when its marker records
    the manifest's sha256 and the payload is in place; the marker
    is written last, so an interrupted fetch never looks complete."""
    marker = os.path.join(cache_root, ".components",
                          item["name"] + ".json")
    try:
        with open(marker) as f:
            if json.load(f).get("sha256") != item["sha256"]:
                return False
    except Exception:
        return False
    return payload_exists()


def _fetch_component(manifest, item, cache_root):
    """Fetch one component archive (or reuse the copy already in
    downloads/), verify its sha256 against the manifest, extract
    it into the cache root and write the marker last. Failures
    raise TinyCError naming the component, the URL tried and the
    cause, with the manual recovery steps appended."""
    comp = manifest["components"]
    base_url = os.environ.get("TINYC_COMPONENT_BASE_URL") \
        or comp["baseUrl"]
    url = base_url.rstrip("/") + "/" + item["file"]
    downloads = os.path.join(cache_root, "downloads")
    os.makedirs(downloads, exist_ok=True)
    archive = os.path.join(downloads, item["file"])
    try:
        if not os.path.exists(archive):
            tmp = f"{archive}.tmp-{os.getpid()}"
            try:
                req = urllib.request.Request(
                    url, headers={"User-Agent": "tinyc-component-fetch"})
                with urllib.request.urlopen(req, timeout=120) as resp, \
                        open(tmp, "wb") as out:
                    while True:
                        chunk = resp.read(1 << 20)
                        if not chunk:
                            break
                        out.write(chunk)
                os.replace(tmp, archive)
            except Exception:
                if os.path.exists(tmp):
                    os.remove(tmp)
                raise
        digest = _sha256_file(archive)
        if digest != item["sha256"]:
            raise TinyCError(
                f"component {item['name']}: sha256 mismatch for "
                f"{archive}: expected {item['sha256']}, got {digest}; "
                "the file is not used")
        with tarfile.open(archive) as tf:
            tf.extractall(cache_root, filter="data")
    except TinyCError:
        raise
    except Exception as e:
        raise TinyCError(
            f"tinyc: component {item['name']} could not be fetched "
            f"automatically from {url}: {e}\n"
            f"To install it manually: download {url} and place the "
            f"file at {archive}, then retry - the archive is "
            "verified against the sha256 recorded in the packaging "
            "manifest before it is used. A different download mirror "
            "can be configured with the TINYC_COMPONENT_BASE_URL "
            "deployment setting.")
    markers = os.path.join(cache_root, ".components")
    os.makedirs(markers, exist_ok=True)
    with open(os.path.join(markers, item["name"] + ".json"), "w") as f:
        json.dump({"name": item["name"], "file": item["file"],
                   "sha256": item["sha256"]}, f)
        f.write("\n")


def _ensure_components(manifest, combo):
    """Make both components of a "component" combination present
    in the cache (fetching whichever is missing) and return the
    cache root the combination resolves against."""
    comp = manifest.get("components")
    if not comp:
        raise TinyCError(
            f"tinyc: combination {combo['host']} x {combo['target']} "
            "is marked as a downloadable component, but the "
            "packaging manifest has no components section; the "
            "package is incomplete")
    cache_root = _component_cache_root(comp["version"])
    items = {i["name"]: i for i in comp.get("items", [])}
    checks = [
        (f"comp-{combo['host']}-{combo['target']}",
         lambda: os.path.exists(os.path.join(cache_root,
                                             combo["binary"]))),
        (f"sysroot-{combo['target']}",
         lambda: os.path.exists(os.path.join(cache_root,
                                             combo["sysroot"]))),
    ]
    for name, payload_exists in checks:
        item = items.get(name)
        if item is None:
            raise TinyCError(
                f"tinyc: the packaging manifest's components section "
                f"has no entry {name} for host {combo['host']} / "
                f"target {combo['target']}; the package is incomplete")
        if not _component_present(cache_root, item, payload_exists):
            _fetch_component(manifest, item, cache_root)
    return cache_root


# ------------------------------------------------------- svc image
#
# Round 213: a flat (none) target's service image is its own
# component, fetched only when a program actually references the
# service surface. The compiler learns that at link time and asks
# the provider registered here (tcc_set_svc_image_provider): the
# provider makes the svcimg component present in the cache and
# names the image file inside it; the compiler then copies the
# image beside the output itself. A fetch failure cannot cross
# the callback boundary as an exception, so it is stashed here
# and the driving call (State.output_file / run_cli) surfaces it
# after the failed compile, in the same shape as every other
# component fetch failure.

# The provider returns the address of a persistent buffer (kept in
# _svc_path_buf), not a fresh string, so the restype is a raw
# pointer: a c_char_p return would make ctypes copy the bytes into
# a buffer it cannot free on every call.
_SVC_IMAGE_FUNC = ctypes.CFUNCTYPE(ctypes.c_void_p,
                                   ctypes.c_void_p, ctypes.c_char_p)
_svc_fetch_error = None
_svc_provider_cb = None
_svc_path_buf = None


def _take_svc_fetch_error():
    global _svc_fetch_error
    err, _svc_fetch_error = _svc_fetch_error, None
    return err


def _svc_image_provider(opaque, imgname_b):
    global _svc_fetch_error, _svc_path_buf
    try:
        imgname = imgname_b.decode()
        r = resolve_native()
        manifest = r["manifest"]
        comp = manifest.get("components")
        if not comp:
            return None
        target = r["target"]
        if not target.endswith("-none"):
            return None
        # The deployment pair for the target: the peer
        # service image and its partition plan, either of
        # which the compiler may ask for by name.
        arch = target[:-len("-none")]
        if imgname not in (f"service-{arch}-peer-none.img",
                           f"peerplan-{arch}.bin"):
            return None
        item = {i["name"]: i for i in comp.get("items", [])}.get(
            f"svcimg-{target}")
        if item is None:
            return None
        cache_root = _component_cache_root(comp["version"])
        img_path = os.path.join(cache_root, "sysroot", target,
                                "lib", "tcc", imgname)
        if not _component_present(
                cache_root, item, lambda: os.path.exists(img_path)):
            try:
                _fetch_component(manifest, item, cache_root)
            except TinyCError as e:
                _svc_fetch_error = str(e)
                return None
        if os.path.exists(img_path):
            _svc_path_buf = ctypes.create_string_buffer(
                os.fsencode(img_path))
            return ctypes.cast(_svc_path_buf, ctypes.c_void_p).value
        return None
    except Exception:
        return None


def _install_svc_provider(lib):
    global _svc_provider_cb
    if _svc_provider_cb is not None:
        return
    if not hasattr(lib, "tcc_set_svc_image_provider"):
        return
    lib.tcc_set_svc_image_provider.argtypes = [ctypes.c_void_p,
                                               ctypes.c_void_p]
    _svc_provider_cb = _SVC_IMAGE_FUNC(_svc_image_provider)
    lib.tcc_set_svc_image_provider(None, _svc_provider_cb)


_resolved = None


def resolve_native():
    """Resolve the (host, target) combination for this process.

    Distribution model: package type x host x target. The host selects
    the dual-form binary under natives/<host>/toolchain/<target>/;
    the target's sysroot (sysroot/<target>/, one copy per target,
    shared across hosts) provides libtcc1.a and the TCC headers.

    Round 212: a base package bundles only the host's own-target
    combination ("included"). Every other combination is marked
    "component": its compiler archive and the target's sysroot
    archive are fetched on first use from the component base URL
    recorded in the manifest's components section, verified against
    the recorded sha256, and extracted into the per-user component
    cache, which holds the same unified layout - so a component
    combination resolves exactly like a bundled one, with the cache
    root in place of the package root. $TINYC_COMPONENT_BASE_URL
    overrides the manifest's base URL and $TINYC_COMPONENT_CACHE
    the cache base directory; both are deployment settings
    (mirrors, CI), not user steps. An archive already present in
    <cache>/downloads/ (a previous download, or one placed there by
    hand after a failed fetch - the failure message says exactly
    where) is used the same way and verified the same way.

    Raises TinyCError naming the host triple and the combinations the
    package does contain when the combination is absent."""
    global _resolved
    if _resolved is not None:
        return _resolved
    host, target = host_triple(), target_triple()
    root = _package_root()
    mf_path = os.path.join(root, "packaging-manifest.json")
    if not os.path.exists(mf_path):
        raise TinyCError(
            "tinyc: packaging-manifest.json not found in this package; "
            "the native distribution is missing (run bundle_native.py)")
    with open(mf_path) as f:
        manifest = json.load(f)
    combos = manifest.get("combinations", [])
    for c in combos:
        if c.get("host") == host and c.get("target") == target:
            if c.get("status") == "component":
                root = _ensure_components(manifest, c)
            _resolved = {
                "host": host,
                "target": target,
                "root": root,
                "manifest": manifest,
                "binary_path": os.path.join(root, c["binary"]),
                "sysroot_dir": os.path.join(root, c["sysroot"]),
                # The runtime directory ({B} base for tcc_set_lib_path)
                # comes from the manifest, staged from the target's
                # dist manifest: lib/tcc on ELF/Mach-O targets, one
                # level up (lib/tcc/win32) on PE targets, whose search
                # paths are {B}/lib and {B}/include.
                "lib_path": (os.path.join(root, c["libPath"])
                             if c.get("libPath") else
                             os.path.join(root, c["sysroot"], "lib", "tcc")),
                # Output formats come from the manifest (copied
                # verbatim from the target's dist manifest); never
                # hardcoded here.
                "outputs": c.get("outputs"),
            }
            return _resolved
    available = ", ".join(f"{c.get('host')} x {c.get('target')}"
                          for c in combos) or "none"
    raise TinyCError(
        f"tinyc: no native build for host {host} / target {target} in "
        f"this package; available combinations: {available}")


def dist_dir():
    """Package root that provided the resolved native build (the
    directory holding packaging-manifest.json)."""
    return resolve_native()["root"]


def native_path():
    env = os.environ.get("TINYC_NATIVE")
    if env:
        return env
    return resolve_native()["binary_path"]


def lib_path():
    """TCC runtime directory of the resolved target sysroot: the
    directory holding TCC's support files and headers in the shape
    libtcc's search paths expect (libtcc1.a beside include/ on
    ELF/Mach-O targets, under lib/ and include/ on PE targets)."""
    return resolve_native()["lib_path"]


_lib = None


# macOS dual-form extraction (mach-o/loader.h): the loadable image
# is the library form the dual-form file carries as its
# (__TINYC,__dylib) section, not the Mach-O executable itself. dyld
# loads the executable and most of its exports resolve, but
# tcc_run_mode does not resolve through dlsym even though dyld_info
# lists _tcc_run_mode in the executable's export trie (CI runs
# 46448380892 and 46469456373); the tinyc_image_* symbols, which
# like tcc_run_mode have no internal caller, are in the same case.
# So on macOS extract those bytes to a cache file and load that real
# dylib instead, exactly as the macOS bundle's extract_dylib glue
# and its C/Python host tests do. Any failure returns None and the
# caller falls back to the dual file itself. Layout: mach_header_64
# (32 bytes), then load commands; a LC_SEGMENT_64 (72 bytes) carries
# its section_64 array (80 bytes each) right after it; section_64
# has size at +40 and file offset at +48.
_MH_MAGIC_64 = 0xfeedfacf
_MH_DYLIB = 0x6
_LC_SEGMENT_64 = 0x19


def _find_embedded_dylib_section(buf):
    """Locate the (__TINYC,__dylib) section of a 64-bit Mach-O file:
    (offset, size) in file bytes, or None when the file is not a
    Mach-O executable carrying the embedded dylib."""
    if len(buf) < 32:
        return None
    if struct.unpack_from("<I", buf, 0)[0] != _MH_MAGIC_64:
        return None
    ncmds = struct.unpack_from("<I", buf, 16)[0]
    off = 32
    for _ in range(ncmds):
        if off + 8 > len(buf):
            return None
        cmd, cmdsize = struct.unpack_from("<II", buf, off)
        if cmdsize < 8 or off + cmdsize > len(buf):
            return None
        if cmd == _LC_SEGMENT_64:
            segname = buf[off + 8:off + 24].split(b"\0", 1)[0]
            nsects = struct.unpack_from("<I", buf, off + 64)[0]
            sec = off + 72
            for _ in range(nsects):
                if sec + 80 > len(buf):
                    return None
                sectname = buf[sec:sec + 16].split(b"\0", 1)[0]
                if segname == b"__TINYC" and sectname == b"__dylib":
                    size = struct.unpack_from("<Q", buf, sec + 40)[0]
                    offset = struct.unpack_from("<I", buf, sec + 48)[0]
                    if size == 0 or offset + size > len(buf):
                        return None
                    return (offset, size)
                sec += 80
        off += cmdsize
    return None


def _is_macho_dylib(buf):
    """Whether bytes are a 64-bit Mach-O dylib (magic + filetype)."""
    if len(buf) < 32:
        return False
    magic, _cputype, _subtype, filetype = struct.unpack_from("<IIII", buf, 0)
    return magic == _MH_MAGIC_64 and filetype == _MH_DYLIB


def _extract_darwin_dylib(dual_path, cache_dir=None):
    """Extract the embedded dylib of a dual-form file to a cache file
    named by the dual file's content hash, and return its path; None
    on any failure. The write is atomic (temp file + replace) and an
    already extracted file of the right size is reused."""
    return _extract_darwin_dylib_detailed(dual_path, cache_dir)[0]


def _extract_darwin_dylib_detailed(dual_path, cache_dir=None):
    """Same extraction, with the outcome spelled out: (path, extracted,
    reason). path is the cache file when extracted is True, None
    otherwise; reason is one of 'extracted', 'cached', 'read-failed',
    'not-a-macho', 'no-dylib-section', 'bad-dylib-magic',
    'cache-write-failed'. _extract_darwin_dylib above is this
    function with the reason discarded, so the two can never
    disagree. The caller prints the reason only when
    TINYC_DARWIN_DEBUG is set, so normal output stays clean while a
    failing CI run can say whether the consumer loaded the extracted
    dylib or fell back to the dual file itself - and why."""
    try:
        with open(dual_path, "rb") as f:
            buf = f.read()
    except OSError:
        return (None, False, "read-failed")
    if len(buf) < 32 or struct.unpack_from("<I", buf, 0)[0] != _MH_MAGIC_64:
        return (None, False, "not-a-macho")
    sect = _find_embedded_dylib_section(buf)
    if sect is None:
        return (None, False, "no-dylib-section")
    offset, size = sect
    dylib = buf[offset:offset + size]
    if not _is_macho_dylib(dylib):
        return (None, False, "bad-dylib-magic")
    digest = hashlib.sha256(buf).hexdigest()[:16]
    if cache_dir is None:
        cache_dir = os.path.join(tempfile.gettempdir(), "tinyc-dylib")
    out_path = os.path.join(cache_dir, f"libtinyc-{digest}.dylib")
    try:
        if (os.path.exists(out_path)
                and os.path.getsize(out_path) == size):
            return (out_path, True, "cached")
        os.makedirs(cache_dir, exist_ok=True)
        tmp = f"{out_path}.tmp-{os.getpid()}"
        with open(tmp, "wb") as f:
            f.write(dylib)
        os.chmod(tmp, 0o755)
        os.replace(tmp, out_path)
    except OSError:
        return (None, False, "cache-write-failed")
    return (out_path, True, "extracted")


def _load():
    global _lib
    if _lib is not None:
        return _lib
    path = native_path()
    # On macOS load the embedded dylib, not the dual-form executable
    # itself (see _extract_darwin_dylib above). Any extraction
    # failure falls back to the dual file, so this cannot break the
    # symbols that resolve today. With TINYC_DARWIN_DEBUG set, the
    # load prints which file was actually loaded and, on fallback,
    # why the extraction failed - without it the two cases are
    # indistinguishable in a consumer log.
    if sys.platform == "darwin":
        _extracted, _ok, _reason = _extract_darwin_dylib_detailed(path)
        if os.environ.get("TINYC_DARWIN_DEBUG"):
            print(f"tinyc: darwin load: {_extracted or path} "
                  f"({'extracted dylib' if _ok else 'fallback to dual'}: "
                  f"{_reason})", file=sys.stderr)
        path = _extracted or path
    lib = ctypes.CDLL(path)
    # On Windows the dual-form file is an EXE loaded as a library:
    # the loader never runs its process entry, so the image's import
    # table is bound by tinyc_init, which must run before any other
    # symbol is prototyped or called. It is called bare on purpose:
    # ctypes' defaults (int restype, no argtypes) already match its
    # int () signature. Other hosts' images are fully initialized by
    # the loader and export no tinyc_init, so nothing changes there.
    if sys.platform == "win32" and hasattr(lib, "tinyc_init"):
        rc = lib.tinyc_init()
        if rc != 0:
            raise TinyCError(
                f"tinyc: tinyc_init failed with code {rc} in "
                f"{native_path()}")
    lib.tcc_new.restype = ctypes.c_void_p
    lib.tcc_compile_string.restype = ctypes.c_int
    lib.tcc_compile_string.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    # Cross builds (host != target) export no tcc_relocate/tcc_run:
    # relocating target code into this process is native-only.
    if hasattr(lib, "tcc_relocate"):
        lib.tcc_relocate.restype = ctypes.c_int
        lib.tcc_relocate.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    lib.tcc_get_symbol.restype = ctypes.c_void_p
    lib.tcc_get_symbol.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.tcc_add_symbol.restype = ctypes.c_int
    lib.tcc_add_symbol.argtypes = [ctypes.c_void_p, ctypes.c_char_p,
                                   ctypes.c_void_p]
    lib.tcc_add_include_path.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.tcc_add_sysinclude_path.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.tcc_add_library_path.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.tcc_add_library.restype = ctypes.c_int
    lib.tcc_add_library.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.tcc_add_file.restype = ctypes.c_int
    lib.tcc_add_file.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.tcc_define_symbol.argtypes = [ctypes.c_void_p, ctypes.c_char_p,
                                      ctypes.c_char_p]
    lib.tcc_undefine_symbol.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.tcc_set_lib_path.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.tcc_set_output_type.argtypes = [ctypes.c_void_p, ctypes.c_int]
    lib.tcc_output_file.restype = ctypes.c_int
    lib.tcc_output_file.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    if hasattr(lib, "tcc_run"):
        lib.tcc_run.restype = ctypes.c_int
        lib.tcc_run.argtypes = [ctypes.c_void_p, ctypes.c_int,
                                ctypes.POINTER(ctypes.c_char_p)]
    if hasattr(lib, "tcc_run_mode"):
        lib.tcc_run_mode.restype = ctypes.c_int
        lib.tcc_run_mode.argtypes = [ctypes.c_void_p, ctypes.c_int,
                                     ctypes.c_int,
                                     ctypes.POINTER(ctypes.c_char_p),
                                     ctypes.POINTER(_TCCRunStatus)]
    if hasattr(lib, "tinyc_image_load_file"):
        lib.tinyc_image_load_file.restype = ctypes.c_void_p
        lib.tinyc_image_load_file.argtypes = [ctypes.c_char_p]
        lib.tinyc_image_load_memory.restype = ctypes.c_void_p
        lib.tinyc_image_load_memory.argtypes = [ctypes.c_char_p,
                                                ctypes.c_ulong,
                                                ctypes.c_char_p]
        lib.tinyc_image_run.restype = ctypes.c_int
        lib.tinyc_image_run.argtypes = [ctypes.c_void_p, ctypes.c_int,
                                        ctypes.c_int,
                                        ctypes.POINTER(ctypes.c_char_p),
                                        ctypes.POINTER(_TCCRunStatus)]
        lib.tinyc_image_symbol.restype = ctypes.c_void_p
        lib.tinyc_image_symbol.argtypes = [ctypes.c_void_p,
                                           ctypes.c_char_p]
        lib.tinyc_image_free.argtypes = [ctypes.c_void_p]
        lib.tinyc_image_last_error.restype = ctypes.c_char_p
        lib.tinyc_image_last_error.argtypes = []
    lib.tcc_set_error_func.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                       ctypes.c_void_p]
    lib.tcc_set_io.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    lib.tcc_get_io.restype = ctypes.c_void_p
    lib.tcc_get_io.argtypes = [ctypes.c_void_p]
    lib.tcc_delete.argtypes = [ctypes.c_void_p]
    lib.tinyc_main.restype = ctypes.c_int
    lib.tinyc_main.argtypes = [ctypes.c_int,
                               ctypes.POINTER(ctypes.c_char_p)]
    lib.tinyc_main_io.restype = ctypes.c_int
    lib.tinyc_main_io.argtypes = [ctypes.c_int,
                                  ctypes.POINTER(ctypes.c_char_p),
                                  ctypes.c_void_p]
    lib.tcc_io_buffer.restype = ctypes.c_void_p
    lib.tcc_io_buffer_merged.restype = ctypes.c_void_p
    lib.tcc_io_null.restype = ctypes.c_void_p
    lib.tcc_io_stdio.restype = ctypes.c_void_p
    lib.tcc_io_file.restype = ctypes.c_void_p
    lib.tcc_io_file.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
    lib.tcc_io_fd.restype = ctypes.c_void_p
    lib.tcc_io_fd.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int]
    lib.tcc_io_callback.restype = ctypes.c_void_p
    lib.tcc_io_callback.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                    ctypes.c_void_p, ctypes.c_void_p]
    lib.tcc_io_buffer_data.restype = ctypes.c_void_p
    lib.tcc_io_buffer_data.argtypes = [ctypes.c_void_p, ctypes.c_int,
                                       ctypes.POINTER(ctypes.c_size_t)]
    lib.tcc_io_buffer_clear.argtypes = [ctypes.c_void_p]
    lib.tcc_io_free.argtypes = [ctypes.c_void_p]
    _install_svc_provider(lib)
    _lib = lib
    return lib


def _argv(args):
    arr = (ctypes.c_char_p * (len(args) + 1))()
    arr[:] = [a.encode() if isinstance(a, str) else a for a in args] + [None]
    return arr


# --------------------------------------------------------------------- IO

# The buffer argument is c_void_p, not c_char_p: a c_char_p argument
# would hand the callback a NUL-truncated bytes copy of the buffer,
# and writes through it would never reach the C buffer.
_IO_WRITE = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p,
                             ctypes.c_void_p, ctypes.c_size_t)
_IO_READ = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p,
                            ctypes.c_void_p, ctypes.c_size_t)


class IO:
    """A TCCIO object. Pass to run_cli(io=...) or State.set_io(...).

    Build one with the class methods, or pass any of these directly
    where an io argument is accepted:
      - None            -> real stdio (the default)
      - "capture"       -> an IO.buffer(), read .out/.err afterwards
      - a callable      -> called with bytes for both out and err
      - a binary file object (has .write(bytes))
    """

    def __init__(self, ptr, owned=True):
        self._ptr = ptr
        self._owned = owned
        self._keepalive = []

    @property
    def ptr(self):
        return self._ptr

    def close(self):
        if self._ptr and self._owned:
            _load().tcc_io_free(ctypes.c_void_p(self._ptr))
        self._ptr = None
        self._keepalive = []

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    # -- ready-made implementations ------------------------------------
    @staticmethod
    def stdio():
        return IO(_load().tcc_io_stdio(), owned=False)

    @staticmethod
    def null():
        return IO(_load().tcc_io_null(), owned=False)

    @staticmethod
    def buffer(merged=False):
        lib = _load()
        ptr = lib.tcc_io_buffer_merged() if merged else lib.tcc_io_buffer()
        return IO(ptr)

    @staticmethod
    def file(out_path, err_path=None):
        ptr = _load().tcc_io_file(
            out_path.encode() if out_path else None,
            err_path.encode() if err_path else None)
        if not ptr:
            raise TinyCError(f"cannot open IO file: {out_path}")
        return IO(ptr)

    @staticmethod
    def fd(out_fd=-1, err_fd=-1, in_fd=-1):
        return IO(_load().tcc_io_fd(out_fd, err_fd, in_fd))

    @staticmethod
    def callback(out=None, err=None, read_in=None):
        """out/err: callable(bytes) -> int|None; read_in: callable(cap) -> bytes."""
        lib = _load()
        keep = []

        def wrap_write(fn):
            if fn is None:
                return None
            def _w(ctx, buf, n):
                try:
                    data = ctypes.string_at(buf, n)
                    r = fn(data)
                    return n if r is None else int(r)
                except Exception:
                    return -1
            cb = _IO_WRITE(_w)
            keep.append(cb)
            return cb

        def wrap_read(fn):
            if fn is None:
                return None
            def _r(ctx, buf, cap):
                try:
                    data = fn(cap)
                    if not data:
                        return 0
                    ctypes.memmove(buf, data, min(len(data), cap))
                    return min(len(data), cap)
                except Exception:
                    return -1
            cb = _IO_READ(_r)
            keep.append(cb)
            return cb

        ptr = lib.tcc_io_callback(wrap_write(out), wrap_write(err),
                                  wrap_read(read_in), None)
        io = IO(ptr)
        io._keepalive = keep
        return io

    # -- buffer access ---------------------------------------------------
    def _buffer_bytes(self, channel):
        lib = _load()
        n = ctypes.c_size_t()
        p = lib.tcc_io_buffer_data(ctypes.c_void_p(self._ptr), channel,
                                   ctypes.byref(n))
        if not p:
            return b""
        return ctypes.string_at(p, n.value)

    @property
    def out(self):
        return self._buffer_bytes(0)

    @property
    def err(self):
        return self._buffer_bytes(1)

    def clear(self):
        _load().tcc_io_buffer_clear(ctypes.c_void_p(self._ptr))


def _coerce_io(io):
    """Turn the accepted io shorthands into an IO instance (or None)."""
    if io is None or isinstance(io, IO):
        return io
    if io == "capture":
        return IO.buffer()
    if callable(io):
        return IO.callback(out=io, err=io)
    write = getattr(io, "write", None)
    if write is not None:
        return IO.callback(out=lambda b: write(b), err=lambda b: write(b))
    raise TinyCError(f"unsupported io argument: {io!r}")


# --------------------------------------------------------------------- CLI

def run_cli(args, io=None):
    """Run the compiler with command-line arguments, like the tcc
    command. args excludes argv[0] (the native path is filled in, so
    the compiler finds its bundled headers/libraries). Returns the
    exit code; the host process is never exited."""
    lib = _load()
    args = list(args)
    # The binary does not sit next to its runtime in the unified
    # layout, so point TCC at the target sysroot with -B unless the
    # caller already passed one.
    if not any(a == "-B" or a.startswith("-B") for a in args):
        args = ["-B" + lib_path()] + args
    full = [native_path()] + args
    argv = _argv(full)
    io = _coerce_io(io)
    global _svc_fetch_error
    _svc_fetch_error = None
    if io is None:
        rc = lib.tinyc_main(len(full), argv)
    else:
        rc = lib.tinyc_main_io(len(full), argv, ctypes.c_void_p(io.ptr))
    if rc != 0:
        # A service image fetch may have failed inside the
        # compile; its detailed error (component, URL, manual
        # steps) rides along on stderr, next to the compiler's
        # own diagnostic.
        svc_err = _take_svc_fetch_error()
        if svc_err:
            print(svc_err, file=sys.stderr)
    return rc


def run_cli_capture(args):
    """run_cli with a merged-order capture buffer.
    Returns (exit_code, output_bytes)."""
    with IO.buffer(merged=True) as io:
        code = run_cli(args, io=io)
        return code, io.out


# --------------------------------------------------------------------- API

_ERROR_FUNC = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_char_p)


class State:
    """A libtcc TCCState with step-by-step control.

    Errors are collected into .errors (list of str) instead of being
    printed. The bundled distribution's lib path is set automatically
    and the output type defaults to TCC_OUTPUT_MEMORY.
    """

    def __init__(self, output_type=TCC_OUTPUT_MEMORY, io=None):
        lib = _load()
        self._lib = lib
        self._s = lib.tcc_new()
        if not self._s:
            raise TinyCError("tcc_new failed")
        self.errors = []
        self._err_cb = _ERROR_FUNC(
            lambda opaque, msg: self.errors.append(msg.decode("utf-8", "replace")))
        lib.tcc_set_error_func(self._s, None, self._err_cb)
        lib.tcc_set_lib_path(self._s, lib_path().encode())
        if output_type is not None:
            lib.tcc_set_output_type(self._s, output_type)
        self._relocated = False
        self._io = None
        # CFUNCTYPE trampolines of host functions registered with
        # add_symbol; kept alive for the state's lifetime, because
        # the compiled code holds the bare trampoline addresses.
        self._host_symbols = []
        if io is not None:
            self.set_io(io)

    def set_io(self, io):
        """Install an IO on this state only (an IO instance,
        "capture", a callable, or a binary file object; None detaches
        back to stdio). Compiler output of this state that does not
        go through the error callback - -E output, verbose traces,
        run stdio - is routed through it; other states and run_cli
        are unaffected. The state keeps the IO object alive until
        set_io(None), close(), or replacement; do not close the IO
        while it is installed."""
        io = _coerce_io(io)
        self._lib.tcc_set_io(self._s,
                             ctypes.c_void_p(io.ptr) if io else None)
        self._io = io

    def close(self):
        if self._s:
            if self._io is not None:
                self._lib.tcc_set_io(self._s, None)
            self._lib.tcc_delete(ctypes.c_void_p(self._s))
            self._s = None
        self._io = None
        self._host_symbols = []

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _check(self, ret, what):
        if ret != 0:
            detail = "; ".join(self.errors) or "no diagnostics"
            raise TinyCError(f"{what} failed: {detail}")
        return ret

    # dependency management: local real filesystem paths, used as-is
    def add_include_path(self, path):
        self._lib.tcc_add_include_path(self._s, str(path).encode())

    def add_sysinclude_path(self, path):
        self._lib.tcc_add_sysinclude_path(self._s, str(path).encode())

    def add_library_path(self, path):
        self._lib.tcc_add_library_path(self._s, str(path).encode())

    def add_library(self, name):
        return self._check(self._lib.tcc_add_library(
            self._s, str(name).encode()), f"add_library({name})")

    def add_file(self, path):
        return self._check(self._lib.tcc_add_file(
            self._s, str(path).encode()), f"add_file({path})")

    def define_symbol(self, name, value="1"):
        self._lib.tcc_define_symbol(self._s, str(name).encode(),
                                    str(value).encode())

    def undefine_symbol(self, name):
        self._lib.tcc_undefine_symbol(self._s, str(name).encode())

    def add_symbol(self, name, func, restype, *argtypes):
        """Register a Python callable as a host function the compiled
        code can call by name (tcc_add_symbol). The C code declares
        it extern with a matching signature, e.g.
        add_symbol("host_mul", mul, ctypes.c_int, ctypes.c_int,
        ctypes.c_int) serves `extern int host_mul(int, int);`.

        Scope: the registered address is a trampoline into this
        process, so the symbol resolves only for in-process
        execution - MEMORY output after relocate(), reached via
        run() or function(). It is meaningless in a written file:
        once any host symbol is registered, output_file() refuses
        (see there). The trampoline is kept alive by the state until
        close()."""
        cb = ctypes.CFUNCTYPE(restype, *argtypes)(func)
        addr = ctypes.cast(cb, ctypes.c_void_p).value
        ret = self._lib.tcc_add_symbol(self._s, str(name).encode(),
                                       ctypes.c_void_p(addr))
        self._check(ret, f"add_symbol({name})")
        self._host_symbols.append(cb)

    # compilation
    def compile_string(self, source):
        if isinstance(source, str):
            source = source.encode()
        return self._check(self._lib.tcc_compile_string(self._s, source),
                           "compile_string")

    def compile_file(self, path):
        """Queue a source file for compilation (libtcc compiles queued
        files at relocate()/output_file() time)."""
        return self.add_file(path)

    def set_output_type(self, output_type):
        self._lib.tcc_set_output_type(self._s, output_type)

    def output_file(self, path):
        if self._host_symbols:
            raise TinyCError(
                "output_file is not supported after add_symbol: host "
                "symbols are addresses in this process and resolve "
                "only for in-process execution (MEMORY output, "
                "relocate/run); a written file would bake this "
                "process's addresses into the output")
        global _svc_fetch_error
        _svc_fetch_error = None
        rc = self._lib.tcc_output_file(self._s, str(path).encode())
        if rc != 0:
            # When the link failed because the service image
            # could not be fetched, the fetch error (component,
            # URL, manual steps) is the actionable diagnostic;
            # surface it instead of the bare placement error.
            svc_err = _take_svc_fetch_error()
            if svc_err:
                raise TinyCError(svc_err)
        return self._check(rc, f"output_file({path})")

    def _require_native_only(self, symbol):
        if not hasattr(self._lib, symbol):
            r = resolve_native()
            raise TinyCError(
                f"{symbol} is not available for target {r['target']} on "
                f"host {r['host']}: in-process relocation/run requires a "
                "native (host == target) combination; cross combinations "
                "compile to files (output_file / run_cli)")

    def relocate(self):
        self._require_native_only("tcc_relocate")
        ret = self._lib.tcc_relocate(ctypes.c_void_p(self._s), None)
        self._check(ret, "relocate")
        self._relocated = True

    def get_symbol(self, name):
        if not self._relocated:
            self.relocate()
        addr = self._lib.tcc_get_symbol(self._s, str(name).encode())
        if not addr:
            raise TinyCError(f"symbol not found: {name}")
        return addr

    def function(self, name, restype, *argtypes):
        """Return a callable ctypes function for a compiled symbol."""
        addr = self.get_symbol(name)
        return ctypes.CFUNCTYPE(restype, *argtypes)(addr)

    def run(self, args=()):
        """Run the compiled program's main in this process (tcc_run).
        args excludes argv[0]. Returns the program's exit code.
        The program runs in-process: its exit() ends this process."""
        self._require_native_only("tcc_run")
        argv = _argv(["tinyc-run"] + list(args))
        return self._lib.tcc_run(ctypes.c_void_p(self._s), len(args) + 1, argv)

    def run_mode(self, args=(), mode="in-process"):
        """Run the compiled program with an execution mode
        (tcc_run_mode) and return a RunStatus.

        mode "in-process" is run(): the program shares this
        process, and a crash takes the host down with it. Mode
        "subprocess" runs the program in a child process and
        reports how it terminated - exit code, or the signal that
        killed it - while this process stays alive. Neither mode is
        a security sandbox: the child runs with this process's
        credentials.

        On Windows, a subprocess run of a state without host
        symbols goes through a temporary file (whatever the output
        type); only a state that registered host symbols
        (add_symbol) goes through mirror transfer: the relocated
        image is born in a shared memory section and a fresh
        instance of the host program - started with its own
        command line unchanged, the handshake carried in an
        environment variable - maps it at the same address,
        translates the host addresses it contains and jumps to its
        entry; the fresh instance takes over when it loads this
        library, inside tinyc_init. Host addresses that are not
        inside the image or a loaded module (a ctypes callback
        trampoline is one) cannot be transferred and raise."""
        self._require_native_only("tcc_run_mode")
        argv = _argv(["tinyc-run"] + list(args))
        status = _TCCRunStatus()
        rc = self._lib.tcc_run_mode(
            ctypes.c_void_p(self._s), _run_mode_value(mode),
            len(args) + 1, argv, ctypes.byref(status))
        if rc != 0:
            raise TinyCError(
                "run_mode failed: " + ("; ".join(self.errors)
                                       or "the program could not be "
                                          "launched"))
        return RunStatus._from_c(status)


class Image:
    """An executable image (ELF on ELF hosts, PE on Windows) loaded
    by the user-mode loader: the image is mapped, relocated and
    bound by the loader itself and runs without the system loader
    and without being executed from disk. Only
    position-independent images are supported; dependencies found
    next to the image are loaded recursively, other dependencies
    come from the host process."""

    def __init__(self, handle, lib):
        self._img = handle
        self._lib = lib

    def run(self, args=(), mode="in-process", argv0=None):
        """Run the image's entry with the given mode (see
        State.run_mode) and return a RunStatus. args excludes
        argv[0]; argv0 overrides the program name passed as
        argv[0]."""
        argv = _argv([argv0 if argv0 is not None else "tinyc-image"]
                     + list(args))
        status = _TCCRunStatus()
        # argc counts argv[0] plus args; the array _argv built has one
        # more slot for the terminating NULL, which is not an argument
        # (passing len(argv) here used to hand the loader a NULL argv
        # entry past the last argument: on Windows pe_build_cmdlines
        # strlen()s it and faults reading address 0).
        rc = self._lib.tinyc_image_run(
            ctypes.c_void_p(self._img), _run_mode_value(mode),
            len(args) + 1, argv, ctypes.byref(status))
        if rc != 0:
            raise TinyCError("image run failed: "
                             + self._last_error())
        return RunStatus._from_c(status)

    def symbol(self, name):
        """Address of an exported symbol of the image, or None."""
        addr = self._lib.tinyc_image_symbol(
            ctypes.c_void_p(self._img), str(name).encode())
        return addr

    def _last_error(self):
        err = self._lib.tinyc_image_last_error()
        return err.decode("utf-8", "replace") if err else "unknown error"

    def close(self):
        if self._img:
            self._lib.tinyc_image_free(ctypes.c_void_p(self._img))
            self._img = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def __del__(self):
        try:
            self.close()
        except Exception:
            pass


def _image_lib():
    lib = _load()
    if not hasattr(lib, "tinyc_image_load_file"):
        raise TinyCError("the tinyc_image loader is not available "
                         "in this native build")
    return lib


def _image_error(lib):
    err = lib.tinyc_image_last_error()
    return err.decode("utf-8", "replace") if err else "unknown error"


def load_image(path):
    """Load an executable image from a file with the user-mode
    loader and return an Image."""
    lib = _image_lib()
    handle = lib.tinyc_image_load_file(str(path).encode())
    if not handle:
        raise TinyCError(f"cannot load image {path}: "
                         + _image_error(lib))
    return Image(handle, lib)


def load_image_memory(data, name=None):
    """Load an executable image from bytes with the user-mode
    loader and return an Image."""
    lib = _image_lib()
    buf = ctypes.create_string_buffer(bytes(data), len(data))
    handle = lib.tinyc_image_load_memory(
        buf, len(data),
        str(name).encode() if name is not None else None)
    if not handle:
        raise TinyCError("cannot load image from memory: "
                         + _image_error(lib))
    return Image(handle, lib)
