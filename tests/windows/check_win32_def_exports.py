#!/usr/bin/env python3
"""Check the shipped Windows import .def files against the real DLLs.

Every name a shipped .def lists must be exported by the real
Windows DLL of the same name.  A listed name the DLL does not
export becomes a direct import when a program binds the symbol,
and the Windows loader cannot resolve it: the process dies with
STATUS_ENTRYPOINT_NOT_FOUND before main runs.

The check reads the export name tables of this machine's own
System32 DLLs, so it runs on a Windows host.  It covers every
shipped copy of the import definitions: the vendor set the
target sysroots are built from, the browser package's copies,
and the bcrypt compatibility definition.

Exit status is 0 when every listed name resolves, 1 otherwise;
each offending name is printed with its .def file and DLL.
"""

import glob
import os
import struct
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DEF_GLOBS = [
    "vendor-tinycc/win32/lib/*.def",
    "packages/browser/sysroot-lib/x86_64-windows/*.def",
    "libs-config/windows/compat/bcrypt.def",
]


def parse_pe(data):
    e = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e:e + 4] != b"PE\0\0":
        raise ValueError("not a PE image")
    nsec = struct.unpack_from("<H", data, e + 6)[0]
    optsz = struct.unpack_from("<H", data, e + 20)[0]
    opt = e + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    dd = opt + (112 if magic == 0x20B else 96)
    dirs = [struct.unpack_from("<II", data, dd + 8 * i) for i in range(16)]
    secs = []
    for i in range(nsec):
        s = opt + optsz + 40 * i
        vs, va, rs, rp = struct.unpack_from("<IIII", data, s + 8)
        secs.append((va, max(vs, rs), rp))

    def off(rva):
        for va, sz, rp in secs:
            if va <= rva < va + sz:
                return rp + (rva - va)
        return None

    def cstr(o):
        return data[o:data.index(b"\0", o)].decode("ascii", "replace")

    return data, dirs, off, cstr


def dll_exports(path):
    with open(path, "rb") as f:
        data, dirs, off, cstr = parse_pe(f.read())
    if dirs[0][0] == 0:
        return set()
    o = off(dirs[0][0])
    n_names = struct.unpack_from("<I", data, o + 24)[0]
    names_rva = struct.unpack_from("<I", data, o + 32)[0]
    out = set()
    for i in range(n_names):
        (rva,) = struct.unpack_from("<I", data, off(names_rva) + 4 * i)
        out.add(cstr(off(rva)))
    return out


def def_names(path):
    lib, names = None, []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith(";"):
                continue
            if line.upper().startswith("LIBRARY"):
                lib = line.split(None, 1)[1].strip().strip('"')
                continue
            if line.upper() == "EXPORTS":
                continue
            names.append(line.split()[0])
    return lib, names


def main():
    system_root = os.environ.get("SystemRoot")
    if not system_root:
        print("check_win32_def_exports: SystemRoot is not set; "
              "this check runs on a Windows host")
        return 1
    system32 = os.path.join(system_root, "System32")
    failures = 0
    checked = 0
    for pattern in DEF_GLOBS:
        for path in sorted(glob.glob(os.path.join(ROOT, pattern))):
            rel = os.path.relpath(path, ROOT)
            lib, names = def_names(path)
            if lib is None:
                print("%s: no LIBRARY line" % rel)
                failures += 1
                continue
            dll_path = os.path.join(system32, lib)
            if not os.path.isfile(dll_path):
                print("%s: %s not found in %s" % (rel, lib, system32))
                failures += 1
                continue
            exports = dll_exports(dll_path)
            missing = [n for n in names if n not in exports]
            checked += 1
            if missing:
                failures += 1
                print("%s (%s): %d of %d names not exported by the "
                      "real DLL: %s"
                      % (rel, lib, len(missing), len(names),
                         ", ".join(missing)))
            else:
                print("%s (%s): all %d names exported by the real DLL"
                      % (rel, lib, len(names)))
    if failures:
        print("check_win32_def_exports: %d file(s) list names the "
              "real DLLs do not export" % failures)
        return 1
    print("check_win32_def_exports: %d .def files checked, every "
          "listed name resolves against the real DLLs" % checked)
    return 0


if __name__ == "__main__":
    sys.exit(main())
