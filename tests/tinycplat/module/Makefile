# kbuild file for the route A carrier module.
#
# The module hosts the tinycvirt x86 layer inside the Linux kernel:
# run_module.sh stages the layer sources verbatim into layer/ (the
# same files vendor-tinycc/lib ships to the flat cpu-only targets),
# and this module supplies the environment primitives the layer
# calls (the tinycplat_* face) from kernel context. The layer
# translation units include no kernel headers; they see only the
# freestanding include set, exactly as in the flat environment.
OBJECT_FILES_NON_STANDARD := y

obj-m += tinycvirt_routea.o
tinycvirt_routea-y := carrier.o guest.o plat_shim.o plat_asm.o \
	idt_stubs.o \
	layer/tinycvirt-x86_64.o layer/tinycvirt.o \
	layer/tinycvirt-x86_64-ops.o

# The freestanding headers the layer includes (<stddef.h> above
# all) come from the compiler's own include directory; current
# kernel build trees no longer add it for module builds, so it is
# named explicitly. -isystem keeps the repository's freestanding
# headers (found through -I above) ahead of the compiler's.
ccflags-y += -I$(src)/../../../freestanding-include -I$(src)/layer \
	-isystem $(shell $(CC) -print-file-name=include) \
	-fno-stack-protector
