#!/usr/bin/env python3
"""Generate the eVMCS carrier's TLFS structures and field table.

Inputs (reference sources, fetched from the Linux kernel tree,
tags v6.1 / v6.6 - the eVMCS v1 layout is unchanged since its
introduction):

  hyperv-tlfs.h   struct hv_enlightened_vmcs,
                  struct hv_vp_assist_page,
                  struct hv_nested_enlightenments_control,
                  HV_VMX_ENLIGHTENED_CLEAN_FIELD_* values
  evmcs.c         vmcs_field_to_evmcs_1[]: the mapping
                  VMCS field encoding -> (struct member, clean
                  field group) that KVM uses against Hyper-V
  vmx.h           enum vmcs_field: encoding name -> number

Outputs (written next to this script):
  evmcs_tlfs.h    the three structs, verbatim except for the
                  integer type spellings (u32/__u64/... become
                  uint32_t/uint64_t/... for the freestanding
                  translation units: guest.c and evmcs_ops.c;
                  the kernel TU, carrier.c, uses its own
                  kernel-typed view of the two assist fields)
  evmcs_table.h   the field table as {encoding, offsetof,
                  clean mask} rows, so the offsets are computed
                  by the C compiler from the struct definition
                  itself, never hand-copied

The generator cross-checks every name it emits and compiles a
probe program that prints the resulting offsets; a mismatch
anywhere stops the generation.
"""
import re
import subprocess
import sys
import os

HERE = os.path.dirname(os.path.abspath(__file__))
TLFS = sys.argv[1] if len(sys.argv) > 1 else "/tmp/hyperv-tlfs.h"
EVMCS_C = sys.argv[2] if len(sys.argv) > 2 else "/tmp/v6.1-evmcs.c"
VMX_H = sys.argv[3] if len(sys.argv) > 3 else "/tmp/v6.1-vmx.h"


def read(p):
    with open(p) as f:
        return f.read()


def extract_struct(text, name):
    """Return the verbatim text of `struct name { ... };`"""
    m = re.search(r"struct %s \{" % re.escape(name), text)
    if not m:
        sys.exit("struct %s not found" % name)
    start = m.start()
    i = text.index("{", start)
    depth = 0
    j = i
    while True:
        if text[j] == "{":
            depth += 1
        elif text[j] == "}":
            depth -= 1
            if depth == 0:
                break
        j += 1
    end = text.index(";", j) + 1
    return text[start:end]


def respell(s):
    s = re.sub(r"\b__u8\b", "uint8_t", s)
    s = re.sub(r"\b__u16\b", "uint16_t", s)
    s = re.sub(r"\b__u32\b", "uint32_t", s)
    s = re.sub(r"\b__u64\b", "uint64_t", s)
    s = re.sub(r"\bu8\b", "uint8_t", s)
    s = re.sub(r"\bu16\b", "uint16_t", s)
    s = re.sub(r"\bu32\b", "uint32_t", s)
    s = re.sub(r"\bu64\b", "uint64_t", s)
    s = s.replace("__packed", "__attribute__((packed))")
    return s


def struct_members(struct_text):
    """Member names declared in a struct body (best effort: the
    offsetof probe compile is the real check)."""
    names = set()
    for line in struct_text.splitlines():
        line = line.strip()
        m = re.match(r"(?:uint8_t|uint16_t|uint32_t|uint64_t)\s+"
                     r"([A-Za-z_][A-Za-z0-9_]*)(\s*\[[^]]*\])?\s*;",
                     line)
        if m:
            names.add(m.group(1))
    return names


def main():
    tlfs = read(TLFS)
    evmcs_c = read(EVMCS_C)
    vmx_h = read(VMX_H)

    # --- clean field mask values ---------------------------------
    clean_vals = {}
    for m in re.finditer(
            r"#define\s+(HV_VMX_ENLIGHTENED_CLEAN_FIELD_[A-Z0-9_]+)\s+"
            r"(BIT\((\d+)\)|0x[0-9A-Fa-f]+|\d+)", tlfs):
        name, _, bit = m.group(1), m.group(2), m.group(3)
        if bit is not None:
            clean_vals[name] = 1 << int(bit)
        else:
            clean_vals[name] = int(m.group(2), 0)
    if clean_vals.get("HV_VMX_ENLIGHTENED_CLEAN_FIELD_ALL") != 0xFFFF:
        sys.exit("clean field values not parsed as expected")

    # --- VMCS field encodings ------------------------------------
    enc_vals = {}
    for m in re.finditer(r"^\s*([A-Z][A-Z0-9_]+)\s*=\s*(0x[0-9A-Fa-f]+)\s*,",
                         vmx_h, re.M):
        enc_vals[m.group(1)] = int(m.group(2), 16)

    # --- KVM's field table (comments stripped first: the file ---
    # --- carries a commented-out block of extra entries) ---------
    evmcs_nc = re.sub(r"/\*.*?\*/", "", evmcs_c, flags=re.S)
    rows = []
    seen_enc = set()
    for m in re.finditer(
            r"EVMCS1_FIELD\(\s*([A-Z0-9_]+)\s*,\s*([a-z0-9_]+)\s*,"
            r"\s*(HV_VMX_ENLIGHTENED_CLEAN_FIELD_[A-Z0-9_]+)\s*\)",
            evmcs_nc):
        enc_name, member, clean_name = m.groups()
        if enc_name not in enc_vals:
            sys.exit("encoding %s not in vmx.h" % enc_name)
        if clean_name not in clean_vals:
            sys.exit("clean macro %s not parsed" % clean_name)
        enc = enc_vals[enc_name]
        if enc in seen_enc:
            sys.exit("duplicate encoding 0x%x" % enc)
        seen_enc.add(enc)
        rows.append((enc, enc_name, member, clean_name,
                     clean_vals[clean_name]))
    if len(rows) < 100:
        sys.exit("suspiciously few field rows: %d" % len(rows))
    rows.sort()

    # --- structs ---------------------------------------------------
    s_nec = extract_struct(tlfs, "hv_nested_enlightenments_control")
    s_vpap = extract_struct(tlfs, "hv_vp_assist_page")
    s_evmcs = extract_struct(tlfs, "hv_enlightened_vmcs")
    members = struct_members(respell(s_evmcs))
    for _, _, member, _, _ in rows:
        if member not in members:
            sys.exit("member %s not found in hv_enlightened_vmcs"
                     % member)
    for special in ("hv_clean_fields", "hv_vp_id", "guest_rip",
                    "vm_exit_reason", "vm_instruction_error"):
        if special not in members:
            sys.exit("special member %s missing" % special)

    hdr = """/* Generated by gen_evmcs.py from the Linux kernel's
 * hyperv-tlfs.h (tags v6.1/v6.6): the Hyper-V TLFS structures
 * for enlightened VMCS and the VP assist page, verbatim except
 * for integer type spellings (uintN_t, so the header serves
 * both the kernel carrier and the freestanding payload TU).
 * Do not edit by hand; regenerate. */
#ifndef EVMCS_TLFS_H
#define EVMCS_TLFS_H

#include <stdint.h>
#include <stddef.h>

%s

%s

%s

#endif /* EVMCS_TLFS_H */
""" % (respell(s_nec), respell(s_vpap), respell(s_evmcs))
    with open(os.path.join(HERE, "evmcs_tlfs.h"), "w") as f:
        f.write(hdr)

    lines = []
    lines.append("/* Generated by gen_evmcs.py from the Linux "
                 "kernel's arch/x86/kvm/vmx/evmcs.c (v6.1):")
    lines.append(" * vmcs_field_to_evmcs_1[], the VMCS field -> "
                 "enlightened VMCS")
    lines.append(" * mapping KVM uses against Hyper-V. Offsets "
                 "are offsetof()")
    lines.append(" * expressions over evmcs_tlfs.h, computed by "
                 "the compiler;")
    lines.append(" * clean masks are the TLFS group bits. Do not "
                 "edit by hand. */")
    lines.append("struct evmcs_field_rec {")
    lines.append("    uint16_t enc;")
    lines.append("    uint16_t off;")
    lines.append("    uint16_t clean;")
    lines.append("};")
    lines.append("")
    lines.append("static const struct evmcs_field_rec "
                 "evmcs_fields[] = {")
    for enc, enc_name, member, clean_name, clean in rows:
        lines.append("    { 0x%04x, offsetof(struct "
                     "hv_enlightened_vmcs, %s), 0x%04x },"
                     " /* %s / %s */"
                     % (enc, member, clean, enc_name, clean_name))
    lines.append("};")
    lines.append("")
    lines.append("#define EVMCS_NFIELDS "
                 "(sizeof(evmcs_fields) / sizeof(evmcs_fields[0]))")
    lines.append("")
    with open(os.path.join(HERE, "evmcs_table.h"), "w") as f:
        f.write("\n".join(lines))

    # --- offsetof probe ------------------------------------------
    probe = ["#include <stdio.h>",
             "#include <stdint.h>",
             "#include <stddef.h>",
             '#include "evmcs_tlfs.h"',
             '#include "evmcs_table.h"',
             "int main(void) {",
             '    printf("sizeof_evmcs=%zu\\n", '
             'sizeof(struct hv_enlightened_vmcs));',
             '    printf("sizeof_vpap=%zu\\n", '
             'sizeof(struct hv_vp_assist_page));']
    for name in ("hv_clean_fields", "hv_vp_id", "guest_rip",
                 "guest_rsp", "vm_exit_reason",
                 "vm_instruction_error", "ept_pointer",
                 "vm_entry_controls", "guest_cr4"):
        probe.append('    printf("off_%s=%%zu\\n", offsetof('
                     'struct hv_enlightened_vmcs, %s));' % (name, name))
    probe.append('    printf("off_vpap_enlighten_vmentry=%zu\\n", '
                 'offsetof(struct hv_vp_assist_page, '
                 'enlighten_vmentry));')
    probe.append('    printf("off_vpap_current_nested_vmcs=%zu\\n", '
                 'offsetof(struct hv_vp_assist_page, '
                 'current_nested_vmcs));')
    probe.append('    printf("nfields=%zu\\n", EVMCS_NFIELDS);')
    probe.append("    return 0;")
    probe.append("}")
    probe_c = os.path.join(HERE, "_offprobe.c")
    with open(probe_c, "w") as f:
        f.write("\n".join(probe) + "\n")
    out = subprocess.run(
        ["gcc", "-Wall", "-Wextra", "-I", HERE, probe_c, "-o",
         os.path.join(HERE, "_offprobe")],
        capture_output=True, text=True)
    if out.returncode != 0:
        sys.exit("offsetof probe failed to compile:\n" + out.stderr)
    run = subprocess.run([os.path.join(HERE, "_offprobe")],
                         capture_output=True, text=True)
    os.unlink(probe_c)
    os.unlink(os.path.join(HERE, "_offprobe"))
    print(run.stdout, end="")
    print("generated evmcs_tlfs.h and evmcs_table.h: %d field rows"
          % len(rows))


if __name__ == "__main__":
    main()
