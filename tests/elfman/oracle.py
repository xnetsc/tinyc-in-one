#!/usr/bin/env python3
"""Independent truth for the elfman acceptance.

Walks the closure of the given roots over the staging
root with readelf as the only ELF reader, applying the
documented search rules (the header contract of
tinycelfman.h) in a second, independent implementation,
and compares the result - entry set, SHA-384 values,
sizes, link kinds - against the library's own output
(usergen entries mode) and the emitted fragment.

usage: oracle.py <staging> <libpaths|-> <entries-file>
       <fragment-file> <root>...
"""
import hashlib
import os
import subprocess
import sys

DEFAULTS = ["/lib", "/usr/lib"]


def readelf_info(host):
    out = subprocess.run(["readelf", "-d", "-W", host],
                         capture_output=True, text=True,
                         check=True).stdout
    needed, rpath, runpath = [], None, None
    for line in out.splitlines():
        if "(NEEDED)" in line:
            needed.append(line.split("[", 1)[1].rstrip("]"))
        elif "(RPATH)" in line:
            rpath = line.split("[", 1)[1].rstrip("]")
        elif "(RUNPATH)" in line:
            runpath = line.split("[", 1)[1].rstrip("]")
    out = subprocess.run(["readelf", "-l", "-W", host],
                         capture_output=True, text=True,
                         check=True).stdout
    interp = None
    for line in out.splitlines():
        if "Requesting program interpreter:" in line:
            interp = line.split(":", 1)[1].strip().rstrip("]")
    return needed, rpath, runpath, interp


def expand(s, origin):
    out = ""
    i = 0
    while i < len(s):
        if s[i] != "$":
            out += s[i]
            i += 1
            continue
        j = i + 1
        braced = j < len(s) and s[j] == "{"
        if braced:
            j += 1
        k = j
        while k < len(s) and (s[k].isalnum() or s[k] == "_"):
            k += 1
        name = s[j:k]
        end = k + 1 if braced and k < len(s) and s[k] == "}" else k
        if name == "ORIGIN":
            out += origin
            i = end
        elif name == "LIB":
            out += "lib"
            i = end
        elif name == "PLATFORM":
            i = end
        else:
            out += "$"
            i += 1
    return out


def norm(p):
    absolute = p.startswith("/")
    parts = []
    for c in p.split("/"):
        if c in ("", "."):
            continue
        if c == "..":
            if parts and parts[-1] != "..":
                parts.pop()
            elif not absolute:
                parts.append(c)
            continue
        parts.append(c)
    r = "/".join(parts)
    if absolute:
        r = "/" + r
    return r if r else ("/" if absolute else ".")


def join(d, name):
    if name.startswith("/"):
        return norm(name)
    return norm(d + "/" + name)


def dirname(p):
    if "/" not in p:
        return "."
    d = p.rsplit("/", 1)[0]
    return d if d else "/"


class Oracle:
    def __init__(self, staging, libpaths):
        self.staging = staging
        self.libpaths = libpaths
        self.entries = {}   # path -> (hex, size, kind)
        self.objects = {}   # load path -> loader load path
        self.info = {}      # load path -> (needed, rpath, runpath)
        self.queue = []

    def host(self, tpath):
        if tpath.startswith("/"):
            return self.staging + tpath
        return self.staging + "/" + tpath

    def exists(self, tpath):
        return os.path.lexists(self.host(tpath))

    def enter(self, tpath, loader):
        if tpath in self.objects:
            return
        cur = tpath
        hops = 0
        while os.path.islink(self.host(cur)):
            target = os.readlink(self.host(cur))
            h = hashlib.sha384(target.encode()).hexdigest()
            self.entries[cur] = (h, len(target.encode()), "link")
            cur = join(dirname(cur), target)
            hops += 1
            if hops > 40:
                raise SystemExit("oracle: link loop at " + tpath)
        data = open(self.host(cur), "rb").read()
        self.entries[cur] = (hashlib.sha384(data).hexdigest(),
                             len(data), "file")
        needed, rpath, runpath, interp = readelf_info(self.host(cur))
        self.objects[tpath] = loader
        self.info[tpath] = (needed, rpath, runpath)
        self.queue.append((tpath, interp))

    def resolve(self, requester, soname):
        needed_by = requester
        if "/" in expand(soname, dirname(requester)):
            cand = expand(soname, dirname(requester))
            if not cand.startswith("/"):
                cand = norm("/" + cand)
            return cand if self.exists(cand) else None
        req_rpath, req_runpath = self.info[requester][1], \
            self.info[requester][2]
        if req_runpath is None:
            chain = []
            cur = requester
            while cur is not None:
                chain.append(cur)
                cur = self.objects[cur]
            for obj in chain:
                rp = self.info[obj][1]
                if rp:
                    for d in rp.split(":"):
                        if not d:
                            continue
                        cand = join(expand(d, dirname(obj)), soname)
                        if self.exists(cand):
                            return cand
        for d in self.libpaths:
            cand = join(d, soname)
            if self.exists(cand):
                return cand
        if req_runpath is not None:
            for d in req_runpath.split(":"):
                if not d:
                    continue
                cand = join(expand(d, dirname(requester)), soname)
                if self.exists(cand):
                    return cand
        for d in DEFAULTS:
            cand = join(d, soname)
            if self.exists(cand):
                return cand
        return None

    def walk(self, roots):
        for r in roots:
            self.enter(r, None)
        i = 0
        while i < len(self.queue):
            tpath, interp = self.queue[i]
            i += 1
            if interp:
                self.enter(interp, tpath)
            for soname in self.info[tpath][0]:
                resolved = self.resolve(tpath, soname)
                if resolved is None:
                    raise SystemExit(
                        "oracle: cannot resolve %s for %s"
                        % (soname, tpath))
                self.enter(resolved, tpath)


def main():
    staging = sys.argv[1]
    libpaths = [] if sys.argv[2] == "-" else sys.argv[2].split(":")
    entries_file, fragment_file = sys.argv[3], sys.argv[4]
    roots = sys.argv[5:]

    oracle = Oracle(staging, libpaths)
    oracle.walk(roots)

    actual = {}
    for line in open(entries_file):
        parts = line.split()
        if len(parts) != 5 or parts[0] != "ENTRY":
            print("oracle: bad entries line: " + line)
            return 1
        _, path, size, kind, hexv = parts
        actual[path] = (hexv, int(size), kind)
    if actual != oracle.entries:
        print("oracle: ENTRY SET MISMATCH")
        for p in sorted(set(actual) | set(oracle.entries)):
            if actual.get(p) != oracle.entries.get(p):
                print("  %s: library=%s oracle=%s"
                      % (p, actual.get(p), oracle.entries.get(p)))
        return 1

    want = "".join(
        "file %s %s\n" % (oracle.entries[p][0], p)
        for p in sorted(oracle.entries))
    got = open(fragment_file).read()
    if got != want:
        print("oracle: FRAGMENT MISMATCH")
        print("--- library ---\n" + got)
        print("--- oracle ---\n" + want)
        return 1
    print("oracle: closure of %d files matches (%d roots)"
          % (len(oracle.entries), len(roots)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
