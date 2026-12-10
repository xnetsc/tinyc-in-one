#!/usr/bin/env python3
# minSdk API-level check for the AAR's Java sources (run by
# build.sh jvm-test; see the "API-level check" section there).
#
# Why this exists: the AAR declares minSdk 24, but the normal
# compile uses the compileSdk android.jar, which declares every
# current API, and the JDK's own java.* classes shadow the
# device's - so a call to an API that only exists on newer
# Android versions compiles cleanly and only fails on a real
# device, as NoSuchMethodError (round 221: InputStream.
# readAllBytes in TinycAssets.initCross, API 34 on Android,
# dead on the API 30 emulator; java.nio.file.Files in
# TinycComponents, API 26, dead below that).
#
# What it does: parse the compiled .class files of the AAR's
# main sources, collect every symbolic reference they make
# (field/method/interface-method refs, method handles, and
# every type name appearing in a descriptor or a Class constant),
# and resolve each one against the class/member surface of the
# minSdk android.jar (walking superclasses and interfaces).
# Anything that does not resolve is reported and fails the
# check. Reflection-based access is not covered (the AAR's
# sources make none against platform APIs).
#
# Compiling against the minSdk jar as -bootclasspath instead
# was tried and rejected: javac then needs
# java.lang.invoke.MethodHandles$Lookup for lambda translation,
# which the API 24 jar does not contain (java.lang.invoke is
# API 26), and the compiler crashes - the check would force
# lambda-free source on the shipped code for its own sake.
#
# Allowlist: a reference that is safe only because of a runtime
# SDK_INT guard cannot be distinguished by this scan, so each
# such reference must be listed below by exact (class, name,
# descriptor) with its guard named. The list is the complete
# set of exceptions; anything not listed and not resolvable at
# minSdk fails. Keep it in sync with the guard sites.
ALLOWED_REFS = {
    # Context.bindService(Intent, int, Executor, ServiceConnection)
    # is an API 29 overload. Its only call site is guarded by
    # Build.VERSION.SDK_INT >= 29 in TinycRunnerClient.bindAndRun;
    # below 29 the three-arg overload is used. Guard and this
    # entry must be changed together.
    ("android/content/Context", "bindService",
     "(Landroid/content/Intent;ILjava/util/concurrent/Executor;"
     "Landroid/content/ServiceConnection;)Z"),
}

# invokedynamic bootstrap factories: produced by javac for
# lambdas / string concatenation, rewritten by D8 desugaring in
# the AAR build; they are not device API references.
BOOTSTRAP_FACTORIES = {
    ("java/lang/invoke/LambdaMetafactory", "metafactory"),
    ("java/lang/invoke/LambdaMetafactory", "altMetafactory"),
    ("java/lang/invoke/StringConcatFactory", "makeConcat"),
    ("java/lang/invoke/StringConcatFactory", "makeConcatWithConstants"),
}

# The bootstrap machinery's own types: javac also parks Class
# constants for these in the pool as companions of the bootstrap
# (the lookup class, the factory's signature types). Exempt from
# the type-presence check only - member references to them are
# still checked, so a source-level use (e.g. calling
# MethodHandles.lookup()) is still caught.
BOOTSTRAP_MACHINERY_TYPES = {
    "java/lang/invoke/CallSite",
    "java/lang/invoke/LambdaMetafactory",
    "java/lang/invoke/MethodHandle",
    "java/lang/invoke/MethodHandles",
    "java/lang/invoke/MethodHandles$Lookup",
    "java/lang/invoke/MethodType",
    "java/lang/invoke/StringConcatFactory",
}

import os
import struct
import sys
import zipfile


class ClassInfo(object):
    __slots__ = ("name", "super_name", "interfaces", "methods",
                 "fields", "member_refs", "type_names")

    def __init__(self):
        self.name = None
        self.super_name = None
        self.interfaces = []
        self.methods = set()
        self.fields = set()
        self.member_refs = []   # (class, name, desc, kind)
        self.type_names = set()  # internal names from descriptors/Class


def _desc_types(desc, out):
    i = 0
    while i < len(desc):
        c = desc[i]
        if c == "L":
            j = desc.index(";", i)
            out.add(desc[i + 1:j])
            i = j + 1
        else:
            i += 1


def parse_class(data):
    if data[:4] != b"\xca\xfe\xba\xbe":
        raise ValueError("not a class file")
    pos = 8
    cp_count = struct.unpack_from(">H", data, pos)[0]
    pos += 2
    cp = [None] * cp_count
    i = 1
    while i < cp_count:
        tag = data[pos]
        pos += 1
        if tag == 1:  # Utf8
            ln = struct.unpack_from(">H", data, pos)[0]
            pos += 2
            cp[i] = (1, data[pos:pos + ln].decode("utf-8", "replace"))
            pos += ln
        elif tag in (7, 8, 16, 19, 20):  # Class, String, MethodType, Module, Package
            cp[i] = (tag, struct.unpack_from(">H", data, pos)[0])
            pos += 2
        elif tag in (9, 10, 11, 12, 17, 18):  # refs, NameAndType, Dynamic, InvokeDynamic
            a, b = struct.unpack_from(">HH", data, pos)
            cp[i] = (tag, a, b)
            pos += 4
        elif tag == 15:  # MethodHandle
            cp[i] = (15, data[pos], struct.unpack_from(">H", data, pos + 1)[0])
            pos += 3
        elif tag in (3, 4):  # Integer, Float
            cp[i] = (tag,)
            pos += 4
        elif tag in (5, 6):  # Long, Double (two slots)
            cp[i] = (tag,)
            pos += 8
            i += 1
        else:
            raise ValueError("unknown constant pool tag %d" % tag)
        i += 1

    def utf(idx):
        return cp[idx][1]

    def class_name(idx):
        return utf(cp[idx][1])

    info = ClassInfo()
    # access, this, super, interfaces
    pos += 2
    this_idx, super_idx, iface_count = struct.unpack_from(">HHH", data, pos)
    pos += 6
    info.name = class_name(this_idx)
    info.super_name = class_name(super_idx) if super_idx else None
    for _ in range(iface_count):
        idx = struct.unpack_from(">H", data, pos)[0]
        pos += 2
        info.interfaces.append(class_name(idx))

    # symbolic references from the constant pool
    for entry in cp:
        if entry is None:
            continue
        tag = entry[0]
        if tag == 7:  # Class
            nm = utf(entry[1])
            if nm.startswith("["):
                _desc_types(nm, info.type_names)
            else:
                info.type_names.add(nm)
        elif tag in (9, 10, 11):  # Field/Method/InterfaceMethod ref
            cname = class_name(entry[1])
            nt = cp[entry[2]]
            name, desc = utf(nt[1]), utf(nt[2])
            if cname.startswith("["):
                # Array types are JVM built-ins (their only members
                # are Object's, plus clone); only the element type
                # is a real API reference.
                _desc_types(cname, info.type_names)
                continue
            if (cname, name) in BOOTSTRAP_FACTORIES:
                continue
            kind = {9: "field", 10: "method", 11: "method"}[tag]
            info.member_refs.append((cname, name, desc, kind))
            info.type_names.add(cname)
            _desc_types(desc, info.type_names)
        elif tag == 15:  # MethodHandle -> the ref it points at
            ref = cp[entry[2]]
            if ref is not None and ref[0] in (9, 10, 11):
                cname = class_name(ref[1])
                nt = cp[ref[2]]
                name, desc = utf(nt[1]), utf(nt[2])
                if (cname, name) in BOOTSTRAP_FACTORIES:
                    # A lambda/string-concat bootstrap: its whole
                    # signature is compiler machinery (see the
                    # BOOTSTRAP_FACTORIES note), not an API use.
                    continue
                info.member_refs.append((cname, name, desc, "handle"))
                if not cname.startswith("["):
                    info.type_names.add(cname)
                _desc_types(desc, info.type_names)

    def members(target, pos):
        count = struct.unpack_from(">H", data, pos)[0]
        pos += 2
        for _ in range(count):
            _acc, name_idx, desc_idx, attr_count = struct.unpack_from(
                ">HHHH", data, pos)
            pos += 8
            desc = utf(desc_idx)
            target.add((utf(name_idx), desc))
            _desc_types(desc, info.type_names)
            for _ in range(attr_count):
                pos += 2
                ln = struct.unpack_from(">I", data, pos)[0]
                pos += 4 + ln
        return pos

    pos = members(info.fields, pos)
    pos = members(info.methods, pos)
    return info


def load_jar_surface(jar_path):
    surface = {}
    with zipfile.ZipFile(jar_path) as z:
        for name in z.namelist():
            if name.endswith(".class"):
                info = parse_class(z.read(name))
                surface[info.name] = info
    return surface


def load_classes_dir(classes_dir):
    out = []
    for root, _dirs, files in os.walk(classes_dir):
        for f in files:
            if f.endswith(".class"):
                with open(os.path.join(root, f), "rb") as fh:
                    out.append(parse_class(fh.read()))
    return out


def member_resolves(surface, cls, name, desc, kind):
    seen = set()
    stack = [cls]
    while stack:
        cur = stack.pop()
        if cur in seen:
            continue
        seen.add(cur)
        info = surface.get(cur)
        if info is None:
            continue
        table = info.fields if kind == "field" else info.methods
        if (name, desc) in table:
            return True
        if info.super_name:
            stack.append(info.super_name)
        stack.extend(info.interfaces)
    return False


def main(argv):
    if len(argv) != 4:
        print("usage: check_api_level.py <classes-dir> <api-jar> <min-sdk>",
              file=sys.stderr)
        return 2
    classes_dir, jar_path, min_sdk = argv[1], argv[2], argv[3]

    surface = load_jar_surface(jar_path)
    ours = load_classes_dir(classes_dir)
    for info in ours:
        surface[info.name] = info

    violations = []
    allowed_hits = []
    checked_refs = 0
    for info in ours:
        for (cls, name, desc, kind) in info.member_refs:
            if (cls, name) in BOOTSTRAP_FACTORIES:
                continue
            if cls not in surface:
                violations.append(
                    "%s: %s %s.%s%s - class not in the API %s surface"
                    % (info.name, kind, cls, name, desc, min_sdk))
                continue
            checked_refs += 1
            if member_resolves(surface, cls, name, desc, kind):
                continue
            if (cls, name, desc) in ALLOWED_REFS:
                allowed_hits.append("%s.%s%s" % (cls, name, desc))
                continue
            violations.append(
                "%s: %s %s.%s%s - not in the API %s surface"
                % (info.name, kind, cls, name, desc, min_sdk))
        for tname in sorted(info.type_names):
            if tname in BOOTSTRAP_MACHINERY_TYPES:
                continue
            if tname not in surface:
                violations.append(
                    "%s: type %s - not in the API %s surface"
                    % (info.name, tname, min_sdk))

    for hit in sorted(set(allowed_hits)):
        print("API-LEVEL note: allowlisted guarded reference used: " + hit)
    if violations:
        for v in sorted(set(violations)):
            print("API-LEVEL violation: " + v)
        print("API-LEVEL FAIL: %d violation(s) against API %s "
              "(%d classes scanned)" % (len(set(violations)), min_sdk,
                                        len(ours)))
        return 1
    print("API-LEVEL OK: %d classes, %d member references resolve "
          "against API %s" % (len(ours), checked_refs, min_sdk))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
