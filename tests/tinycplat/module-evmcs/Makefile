# kbuild file for the eVMCS carrier module.
#
# The module hosts the tinycvirt x86 layer inside the Linux
# kernel, presenting the layer's VMCS as a Hyper-V enlightened
# VMCS: run_evmcs_module.sh stages the layer sources verbatim
# into layer/ (the same files vendor-tinycc/lib ships to the
# flat cpu-only targets), and this module supplies the
# environment primitives the layer calls (the tinycplat_* face)
# from kernel context. The layer translation units include no
# kernel headers; they see only the freestanding include set,
# exactly as in the flat environment.
#
# The one deliberate difference from the route A carrier: the
# vendor ops file is NOT linked. Its four VMCS accessors
# (VMREAD/VMWRITE/VMPTRLD/VMPTRST) are the enlightened-VMCS
# implementations in evmcs_ops.c, and the rest of the vendor
# glue (entry/exit glue, VMXON/VMXOFF/VMCLEAR, INVEPT/INVVPID,
# segment readers) is evmcs_glue.S - the vendor ops file with
# only those four wrappers removed and the entry glue renamed,
# a transform the build script re-derives and diffs.
OBJECT_FILES_NON_STANDARD := y

obj-m += tinycvirt_evmcs.o
tinycvirt_evmcs-y := carrier.o guest.o plat_shim.o plat_asm.o \
	idt_stubs.o evmcs_ops.o evmcs_glue.o \
	layer/tinycvirt-x86_64.o layer/tinycvirt.o

# The freestanding headers the layer includes (<stddef.h> above
# all) come from the compiler's own include directory; current
# kernel build trees no longer add it for module builds, so it is
# named explicitly. -isystem keeps the repository's freestanding
# headers (found through -I above) ahead of the compiler's.
ccflags-y += -I$(src)/../../../freestanding-include -I$(src)/layer \
	-isystem $(shell $(CC) -print-file-name=include) \
	-fno-stack-protector
