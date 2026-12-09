savedcmd_/home/hatch/workspace/tinyc-integrate-0520/service-image/src/tinycsvc.o := /home/hatch/workspace/envs/arm-gnu-toolchain/bin/aarch64-none-elf-gcc -Wp,-MMD,/home/hatch/workspace/tinyc-integrate-0520/service-image/src/.tinycsvc.o.d -nostdinc -I/home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include -I./arch/arm64/include/generated -I/home/hatch/workspace/envs/linux-svc/linux-6.6.58/include -I./include -I/home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi -I./arch/arm64/include/generated/uapi -I/home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi -I./include/generated/uapi -include /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/compiler-version.h -include /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kconfig.h -include /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/compiler_types.h -D__KERNEL__ -mlittle-endian -DKASAN_SHADOW_SCALE_SHIFT= -fmacro-prefix-map=/home/hatch/workspace/envs/linux-svc/linux-6.6.58/= -std=gnu11 -fshort-wchar -funsigned-char -fno-common -fno-PIE -fno-strict-aliasing -mgeneral-regs-only -DCONFIG_CC_HAS_K_CONSTRAINT=1 -Wno-psabi -mabi=lp64 -fno-asynchronous-unwind-tables -fno-unwind-tables -mbranch-protection=none -Wa,-march=armv8.5-a -DARM64_ASM_ARCH='"armv8.5-a"' -DKASAN_SHADOW_SCALE_SHIFT= -fno-delete-null-pointer-checks -Os -fno-allow-store-data-races -fno-stack-protector -fno-omit-frame-pointer -fno-optimize-sibling-calls -ftrivial-auto-var-init=zero -fno-stack-clash-protection -falign-functions=4 -fstrict-flex-arrays=3 -fno-strict-overflow -fno-stack-check -fconserve-stack -Wall -Wundef -Werror=implicit-function-declaration -Werror=implicit-int -Werror=return-type -Werror=strict-prototypes -Wno-format-security -Wno-trigraphs -Wno-frame-address -Wno-address-of-packed-member -Wframe-larger-than=2048 -Wno-main -Wno-unused-but-set-variable -Wno-unused-const-variable -Wno-dangling-pointer -Wvla -Wno-pointer-sign -Wcast-function-type -Wno-array-bounds -Wno-alloc-size-larger-than -Wimplicit-fallthrough=5 -Werror=date-time -Werror=incompatible-pointer-types -Werror=designated-init -Wenum-conversion -Wno-unused-but-set-variable -Wno-unused-const-variable -Wno-restrict -Wno-packed-not-aligned -Wno-format-overflow -Wno-format-truncation -Wno-stringop-overflow -Wno-stringop-truncation -Wno-missing-field-initializers -Wno-type-limits -Wno-shift-negative-value -Wno-maybe-uninitialized -Wno-sign-compare -I/home/hatch/workspace/tinyc-integrate-0520/service-image/src/../../freestanding-include  -DMODULE  -DKBUILD_BASENAME='"tinycsvc"' -DKBUILD_MODNAME='"tinycsvc"' -D__KBUILD_MODNAME=kmod_tinycsvc -c -o /home/hatch/workspace/tinyc-integrate-0520/service-image/src/tinycsvc.o /home/hatch/workspace/tinyc-integrate-0520/service-image/src/tinycsvc.c  

source_/home/hatch/workspace/tinyc-integrate-0520/service-image/src/tinycsvc.o := /home/hatch/workspace/tinyc-integrate-0520/service-image/src/tinycsvc.c

deps_/home/hatch/workspace/tinyc-integrate-0520/service-image/src/tinycsvc.o := \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/compiler-version.h \
    $(wildcard include/config/CC_VERSION_TEXT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kconfig.h \
    $(wildcard include/config/CPU_BIG_ENDIAN) \
    $(wildcard include/config/BOOGER) \
    $(wildcard include/config/FOO) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/compiler_types.h \
    $(wildcard include/config/DEBUG_INFO_BTF) \
    $(wildcard include/config/PAHOLE_HAS_BTF_TAG) \
    $(wildcard include/config/FUNCTION_ALIGNMENT) \
    $(wildcard include/config/CC_IS_GCC) \
    $(wildcard include/config/X86_64) \
    $(wildcard include/config/ARM64) \
    $(wildcard include/config/HAVE_ARCH_COMPILER_H) \
    $(wildcard include/config/CC_HAS_ASM_INLINE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/compiler_attributes.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/compiler-gcc.h \
    $(wildcard include/config/RETPOLINE) \
    $(wildcard include/config/GCC_ASM_GOTO_OUTPUT_WORKAROUND) \
    $(wildcard include/config/ARCH_USE_BUILTIN_BSWAP) \
    $(wildcard include/config/SHADOW_CALL_STACK) \
    $(wildcard include/config/KCOV) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/compiler.h \
    $(wildcard include/config/ARM64_PTR_AUTH_KERNEL) \
    $(wildcard include/config/ARM64_PTR_AUTH) \
    $(wildcard include/config/BUILTIN_RETURN_ADDRESS_STRIPS_PAC) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/module.h \
    $(wildcard include/config/MODULES) \
    $(wildcard include/config/SYSFS) \
    $(wildcard include/config/MODULES_TREE_LOOKUP) \
    $(wildcard include/config/LIVEPATCH) \
    $(wildcard include/config/STACKTRACE_BUILD_ID) \
    $(wildcard include/config/ARCH_USES_CFI_TRAPS) \
    $(wildcard include/config/MODULE_SIG) \
    $(wildcard include/config/GENERIC_BUG) \
    $(wildcard include/config/KALLSYMS) \
    $(wildcard include/config/SMP) \
    $(wildcard include/config/TRACEPOINTS) \
    $(wildcard include/config/TREE_SRCU) \
    $(wildcard include/config/BPF_EVENTS) \
    $(wildcard include/config/DEBUG_INFO_BTF_MODULES) \
    $(wildcard include/config/JUMP_LABEL) \
    $(wildcard include/config/TRACING) \
    $(wildcard include/config/EVENT_TRACING) \
    $(wildcard include/config/FTRACE_MCOUNT_RECORD) \
    $(wildcard include/config/KPROBES) \
    $(wildcard include/config/HAVE_STATIC_CALL_INLINE) \
    $(wildcard include/config/KUNIT) \
    $(wildcard include/config/PRINTK_INDEX) \
    $(wildcard include/config/MODULE_UNLOAD) \
    $(wildcard include/config/CONSTRUCTORS) \
    $(wildcard include/config/FUNCTION_ERROR_INJECTION) \
    $(wildcard include/config/DYNAMIC_DEBUG_CORE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/list.h \
    $(wildcard include/config/LIST_HARDENED) \
    $(wildcard include/config/DEBUG_LIST) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/container_of.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/build_bug.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/compiler.h \
    $(wildcard include/config/TRACE_BRANCH_PROFILING) \
    $(wildcard include/config/PROFILE_ALL_BRANCHES) \
    $(wildcard include/config/OBJTOOL) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/rwonce.h \
    $(wildcard include/config/LTO) \
    $(wildcard include/config/AS_HAS_LDAPR) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/rwonce.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kasan-checks.h \
    $(wildcard include/config/KASAN_GENERIC) \
    $(wildcard include/config/KASAN_SW_TAGS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/types.h \
    $(wildcard include/config/HAVE_UID16) \
    $(wildcard include/config/UID16) \
    $(wildcard include/config/ARCH_DMA_ADDR_T_64BIT) \
    $(wildcard include/config/PHYS_ADDR_T_64BIT) \
    $(wildcard include/config/64BIT) \
    $(wildcard include/config/ARCH_32BIT_USTAT_F_TINODE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/types.h \
  arch/arm64/include/generated/uapi/asm/types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/int-ll64.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/int-ll64.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/bitsperlong.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitsperlong.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/bitsperlong.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/posix_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/stddef.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/stddef.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/posix_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/posix_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kcsan-checks.h \
    $(wildcard include/config/KCSAN) \
    $(wildcard include/config/KCSAN_WEAK_MEMORY) \
    $(wildcard include/config/KCSAN_IGNORE_ATOMICS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/poison.h \
    $(wildcard include/config/ILLEGAL_POINTER_VALUE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/const.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/const.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/const.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/barrier.h \
    $(wildcard include/config/ARM64_PSEUDO_NMI) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/alternative-macros.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/bits.h \
  arch/arm64/include/generated/asm/cpucaps.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/insn-def.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/brk-imm.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/stringify.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/barrier.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/stat.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/stat.h \
    $(wildcard include/config/COMPAT) \
  arch/arm64/include/generated/uapi/asm/stat.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/stat.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/stat.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/time.h \
    $(wildcard include/config/POSIX_TIMERS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/cache.h \
    $(wildcard include/config/ARCH_HAS_CACHE_LINE_SIZE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/kernel.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/sysinfo.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/cache.h \
    $(wildcard include/config/KASAN_HW_TAGS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/bitops.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/bits.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/typecheck.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/generic-non-atomic.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/bitops.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/builtin-__ffs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/builtin-ffs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/builtin-__fls.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/builtin-fls.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/ffz.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/fls64.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/sched.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/hweight.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/arch_hweight.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/const_hweight.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/atomic.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/atomic.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/atomic.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/cmpxchg.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/lse.h \
    $(wildcard include/config/ARM64_LSE_ATOMICS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/atomic_ll_sc.h \
    $(wildcard include/config/CC_HAS_K_CONSTRAINT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/atomic/atomic-arch-fallback.h \
    $(wildcard include/config/GENERIC_ATOMIC64) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/atomic/atomic-long.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/atomic/atomic-instrumented.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/instrumented.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kmsan-checks.h \
    $(wildcard include/config/KMSAN) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/instrumented-atomic.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/lock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/instrumented-lock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/non-atomic.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/non-instrumented-non-atomic.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/le.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/byteorder.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/byteorder/little_endian.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/byteorder/little_endian.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/swab.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/swab.h \
  arch/arm64/include/generated/uapi/asm/swab.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/swab.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/byteorder/generic.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bitops/ext2-atomic-setbit.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kasan-enabled.h \
    $(wildcard include/config/KASAN) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/static_key.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/jump_label.h \
    $(wildcard include/config/HAVE_ARCH_JUMP_LABEL_RELATIVE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/bug.h \
    $(wildcard include/config/BUG_ON_DATA_CORRUPTION) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/bug.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/asm-bug.h \
    $(wildcard include/config/DEBUG_BUGVERBOSE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/bug.h \
    $(wildcard include/config/BUG) \
    $(wildcard include/config/GENERIC_BUG_RELATIVE_POINTERS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/instrumentation.h \
    $(wildcard include/config/NOINSTR_VALIDATION) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/once_lite.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/panic.h \
    $(wildcard include/config/PANIC_TIMEOUT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/printk.h \
    $(wildcard include/config/MESSAGE_LOGLEVEL_DEFAULT) \
    $(wildcard include/config/CONSOLE_LOGLEVEL_DEFAULT) \
    $(wildcard include/config/CONSOLE_LOGLEVEL_QUIET) \
    $(wildcard include/config/EARLY_PRINTK) \
    $(wildcard include/config/PRINTK) \
    $(wildcard include/config/DYNAMIC_DEBUG) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/stdarg.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/init.h \
    $(wildcard include/config/HAVE_ARCH_PREL32_RELOCATIONS) \
    $(wildcard include/config/STRICT_KERNEL_RWX) \
    $(wildcard include/config/STRICT_MODULE_RWX) \
    $(wildcard include/config/LTO_CLANG) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kern_levels.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/linkage.h \
    $(wildcard include/config/ARCH_USE_SYM_ANNOTATIONS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/export.h \
    $(wildcard include/config/MODVERSIONS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/linkage.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/ratelimit_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/param.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/param.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/param.h \
    $(wildcard include/config/HZ) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/param.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/spinlock_types_raw.h \
    $(wildcard include/config/DEBUG_SPINLOCK) \
    $(wildcard include/config/DEBUG_LOCK_ALLOC) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/spinlock_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/qspinlock_types.h \
    $(wildcard include/config/NR_CPUS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/qrwlock_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/lockdep_types.h \
    $(wildcard include/config/PROVE_RAW_LOCK_NESTING) \
    $(wildcard include/config/LOCKDEP) \
    $(wildcard include/config/LOCK_STAT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/cputype.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/sysreg.h \
    $(wildcard include/config/BROKEN_GAS_INST) \
    $(wildcard include/config/ARM64_PA_BITS_52) \
    $(wildcard include/config/ARM64_4K_PAGES) \
    $(wildcard include/config/ARM64_16K_PAGES) \
    $(wildcard include/config/ARM64_64K_PAGES) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kasan-tags.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/gpr-num.h \
  arch/arm64/include/generated/asm/sysreg-defs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/bitfield.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/alternative.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/mte-def.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/math64.h \
    $(wildcard include/config/ARCH_SUPPORTS_INT128) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/math.h \
  arch/arm64/include/generated/asm/div64.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/div64.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/math64.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/time64.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/time64.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/time.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/time_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/time32.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/timex.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/timex.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/timex.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/arch_timer.h \
    $(wildcard include/config/ARM_ARCH_TIMER_OOL_WORKAROUND) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/hwcap.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/hwcap.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/cpufeature.h \
    $(wildcard include/config/ARM64_PAN) \
    $(wildcard include/config/ARM64_SW_TTBR0_PAN) \
    $(wildcard include/config/ARM64_SVE) \
    $(wildcard include/config/ARM64_SME) \
    $(wildcard include/config/ARM64_CNP) \
    $(wildcard include/config/ARM64_MTE) \
    $(wildcard include/config/ARM64_DEBUG_PRIORITY_MASKING) \
    $(wildcard include/config/ARM64_BTI) \
    $(wildcard include/config/ARM64_TLB_RANGE) \
    $(wildcard include/config/ARM64_PA_BITS) \
    $(wildcard include/config/ARM64_HW_AFDBM) \
    $(wildcard include/config/ARM64_AMU_EXTN) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kernel.h \
    $(wildcard include/config/PREEMPT_VOLUNTARY_BUILD) \
    $(wildcard include/config/PREEMPT_DYNAMIC) \
    $(wildcard include/config/HAVE_PREEMPT_DYNAMIC_CALL) \
    $(wildcard include/config/HAVE_PREEMPT_DYNAMIC_KEY) \
    $(wildcard include/config/PREEMPT_) \
    $(wildcard include/config/DEBUG_ATOMIC_SLEEP) \
    $(wildcard include/config/MMU) \
    $(wildcard include/config/PROVE_LOCKING) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/align.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/limits.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/limits.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/limits.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/hex.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kstrtox.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/log2.h \
    $(wildcard include/config/ARCH_HAS_ILOG2_U32) \
    $(wildcard include/config/ARCH_HAS_ILOG2_U64) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/minmax.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sprintf.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/static_call_types.h \
    $(wildcard include/config/HAVE_STATIC_CALL) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/instruction_pointer.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/smp.h \
    $(wildcard include/config/UP_LATE_INIT) \
    $(wildcard include/config/DEBUG_PREEMPT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/errno.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/errno.h \
  arch/arm64/include/generated/uapi/asm/errno.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/errno.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/errno-base.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/cpumask.h \
    $(wildcard include/config/FORCE_NR_CPUS) \
    $(wildcard include/config/HOTPLUG_CPU) \
    $(wildcard include/config/DEBUG_PER_CPU_MAPS) \
    $(wildcard include/config/CPUMASK_OFFSTACK) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/threads.h \
    $(wildcard include/config/BASE_SMALL) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/bitmap.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/find.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/string.h \
    $(wildcard include/config/BINARY_PRINTF) \
    $(wildcard include/config/FORTIFY_SOURCE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/err.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/overflow.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/string.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/string.h \
    $(wildcard include/config/ARCH_HAS_UACCESS_FLUSHCACHE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/gfp_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/numa.h \
    $(wildcard include/config/NODES_SHIFT) \
    $(wildcard include/config/NUMA_KEEP_MEMINFO) \
    $(wildcard include/config/NUMA) \
    $(wildcard include/config/HAVE_ARCH_NODE_DEV_GROUP) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/smp_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/llist.h \
    $(wildcard include/config/ARCH_HAVE_NMI_SAFE_CMPXCHG) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/preempt.h \
    $(wildcard include/config/PREEMPT_RT) \
    $(wildcard include/config/PREEMPT_COUNT) \
    $(wildcard include/config/TRACE_PREEMPT_TOGGLE) \
    $(wildcard include/config/PREEMPTION) \
    $(wildcard include/config/PREEMPT_NOTIFIERS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/cleanup.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/preempt.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/thread_info.h \
    $(wildcard include/config/THREAD_INFO_IN_TASK) \
    $(wildcard include/config/GENERIC_ENTRY) \
    $(wildcard include/config/HAVE_ARCH_WITHIN_STACK_FRAMES) \
    $(wildcard include/config/HARDENED_USERCOPY) \
    $(wildcard include/config/SH) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/restart_block.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/current.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/thread_info.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/memory.h \
    $(wildcard include/config/ARM64_VA_BITS) \
    $(wildcard include/config/KASAN_SHADOW_OFFSET) \
    $(wildcard include/config/VMAP_STACK) \
    $(wildcard include/config/RANDOMIZE_BASE) \
    $(wildcard include/config/DEBUG_VIRTUAL) \
    $(wildcard include/config/EFI) \
    $(wildcard include/config/ARM_GIC_V3_ITS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sizes.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/page-def.h \
    $(wildcard include/config/ARM64_PAGE_SHIFT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mmdebug.h \
    $(wildcard include/config/DEBUG_VM) \
    $(wildcard include/config/DEBUG_VM_IRQSOFF) \
    $(wildcard include/config/DEBUG_VM_PGFLAGS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/boot.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/memory_model.h \
    $(wildcard include/config/FLATMEM) \
    $(wildcard include/config/SPARSEMEM_VMEMMAP) \
    $(wildcard include/config/SPARSEMEM) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/pfn.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/stack_pointer.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/smp.h \
    $(wildcard include/config/ARM64_ACPI_PARKING_PROTOCOL) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/percpu.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/percpu.h \
    $(wildcard include/config/HAVE_SETUP_PER_CPU_AREA) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/percpu-defs.h \
    $(wildcard include/config/DEBUG_FORCE_WEAK_PER_CPU) \
    $(wildcard include/config/AMD_MEM_ENCRYPT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/clocksource/arm_arch_timer.h \
    $(wildcard include/config/ARM_ARCH_TIMER) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/timecounter.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/timex.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/time32.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/time.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/uidgid.h \
    $(wildcard include/config/MULTIUSER) \
    $(wildcard include/config/USER_NS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/highuid.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/buildid.h \
    $(wildcard include/config/CRASH_CORE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mm_types.h \
    $(wildcard include/config/HAVE_ALIGNED_STRUCT_PAGE) \
    $(wildcard include/config/MEMCG) \
    $(wildcard include/config/USERFAULTFD) \
    $(wildcard include/config/PER_VMA_LOCK) \
    $(wildcard include/config/ANON_VMA_NAME) \
    $(wildcard include/config/SWAP) \
    $(wildcard include/config/NUMA_BALANCING) \
    $(wildcard include/config/SCHED_MM_CID) \
    $(wildcard include/config/HAVE_ARCH_COMPAT_MMAP_BASES) \
    $(wildcard include/config/MEMBARRIER) \
    $(wildcard include/config/AIO) \
    $(wildcard include/config/MMU_NOTIFIER) \
    $(wildcard include/config/TRANSPARENT_HUGEPAGE) \
    $(wildcard include/config/ARCH_WANT_BATCHED_UNMAP_TLB_FLUSH) \
    $(wildcard include/config/HUGETLB_PAGE) \
    $(wildcard include/config/IOMMU_SVA) \
    $(wildcard include/config/KSM) \
    $(wildcard include/config/LRU_GEN) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mm_types_task.h \
    $(wildcard include/config/SPLIT_PTLOCK_CPUS) \
    $(wildcard include/config/ARCH_ENABLE_SPLIT_PMD_PTLOCK) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/page.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/personality.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/personality.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/pgtable-types.h \
    $(wildcard include/config/PGTABLE_LEVELS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/pgtable-nopud.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/pgtable-nop4d.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/getorder.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/tlbbatch.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/auxvec.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/auxvec.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/auxvec.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kref.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/spinlock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/irqflags.h \
    $(wildcard include/config/TRACE_IRQFLAGS) \
    $(wildcard include/config/IRQSOFF_TRACER) \
    $(wildcard include/config/PREEMPT_TRACER) \
    $(wildcard include/config/DEBUG_IRQFLAGS) \
    $(wildcard include/config/TRACE_IRQFLAGS_SUPPORT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/irqflags.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/ptrace.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/ptrace.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/sve_context.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/bottom_half.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/lockdep.h \
    $(wildcard include/config/DEBUG_LOCKING_API_SELFTESTS) \
  arch/arm64/include/generated/asm/mmiowb.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/mmiowb.h \
    $(wildcard include/config/MMIOWB) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/spinlock_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rwlock_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/spinlock.h \
  arch/arm64/include/generated/asm/qspinlock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/qspinlock.h \
  arch/arm64/include/generated/asm/qrwlock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/qrwlock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/processor.h \
    $(wildcard include/config/KUSER_HELPERS) \
    $(wildcard include/config/ARM64_FORCE_52BIT) \
    $(wildcard include/config/HAVE_HW_BREAKPOINT) \
    $(wildcard include/config/ARM64_TAGGED_ADDR_ABI) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/processor.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/vdso/processor.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/hw_breakpoint.h \
    $(wildcard include/config/CPU_PM) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/virt.h \
    $(wildcard include/config/KVM) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/sections.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/sections.h \
    $(wildcard include/config/HAVE_FUNCTION_DESCRIPTORS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/kasan.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/mte-kasan.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/pgtable-hwdef.h \
    $(wildcard include/config/ARM64_CONT_PTE_SHIFT) \
    $(wildcard include/config/ARM64_CONT_PMD_SHIFT) \
    $(wildcard include/config/ARM64_VA_BITS_52) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/pointer_auth.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/prctl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/random.h \
    $(wildcard include/config/VMGENID) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/random.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/ioctl.h \
  arch/arm64/include/generated/uapi/asm/ioctl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/ioctl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/ioctl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/irqnr.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/irqnr.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/prandom.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/once.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/percpu.h \
    $(wildcard include/config/RANDOM_KMALLOC_CACHES) \
    $(wildcard include/config/NEED_PER_CPU_PAGE_FIRST_CHUNK) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/spectre.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/fpsimd.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/sigcontext.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rwlock.h \
    $(wildcard include/config/PREEMPT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/spinlock_api_smp.h \
    $(wildcard include/config/INLINE_SPIN_LOCK) \
    $(wildcard include/config/INLINE_SPIN_LOCK_BH) \
    $(wildcard include/config/INLINE_SPIN_LOCK_IRQ) \
    $(wildcard include/config/INLINE_SPIN_LOCK_IRQSAVE) \
    $(wildcard include/config/INLINE_SPIN_TRYLOCK) \
    $(wildcard include/config/INLINE_SPIN_TRYLOCK_BH) \
    $(wildcard include/config/UNINLINE_SPIN_UNLOCK) \
    $(wildcard include/config/INLINE_SPIN_UNLOCK_BH) \
    $(wildcard include/config/INLINE_SPIN_UNLOCK_IRQ) \
    $(wildcard include/config/INLINE_SPIN_UNLOCK_IRQRESTORE) \
    $(wildcard include/config/GENERIC_LOCKBREAK) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rwlock_api_smp.h \
    $(wildcard include/config/INLINE_READ_LOCK) \
    $(wildcard include/config/INLINE_WRITE_LOCK) \
    $(wildcard include/config/INLINE_READ_LOCK_BH) \
    $(wildcard include/config/INLINE_WRITE_LOCK_BH) \
    $(wildcard include/config/INLINE_READ_LOCK_IRQ) \
    $(wildcard include/config/INLINE_WRITE_LOCK_IRQ) \
    $(wildcard include/config/INLINE_READ_LOCK_IRQSAVE) \
    $(wildcard include/config/INLINE_WRITE_LOCK_IRQSAVE) \
    $(wildcard include/config/INLINE_READ_TRYLOCK) \
    $(wildcard include/config/INLINE_WRITE_TRYLOCK) \
    $(wildcard include/config/INLINE_READ_UNLOCK) \
    $(wildcard include/config/INLINE_WRITE_UNLOCK) \
    $(wildcard include/config/INLINE_READ_UNLOCK_BH) \
    $(wildcard include/config/INLINE_WRITE_UNLOCK_BH) \
    $(wildcard include/config/INLINE_READ_UNLOCK_IRQ) \
    $(wildcard include/config/INLINE_WRITE_UNLOCK_IRQ) \
    $(wildcard include/config/INLINE_READ_UNLOCK_IRQRESTORE) \
    $(wildcard include/config/INLINE_WRITE_UNLOCK_IRQRESTORE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/refcount.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rbtree.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rbtree_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rcupdate.h \
    $(wildcard include/config/PREEMPT_RCU) \
    $(wildcard include/config/TINY_RCU) \
    $(wildcard include/config/RCU_STRICT_GRACE_PERIOD) \
    $(wildcard include/config/RCU_LAZY) \
    $(wildcard include/config/TASKS_RCU_GENERIC) \
    $(wildcard include/config/RCU_STALL_COMMON) \
    $(wildcard include/config/NO_HZ_FULL) \
    $(wildcard include/config/KVM_XFER_TO_GUEST_WORK) \
    $(wildcard include/config/RCU_NOCB_CPU) \
    $(wildcard include/config/TASKS_RCU) \
    $(wildcard include/config/TASKS_TRACE_RCU) \
    $(wildcard include/config/TASKS_RUDE_RCU) \
    $(wildcard include/config/TREE_RCU) \
    $(wildcard include/config/DEBUG_OBJECTS_RCU_HEAD) \
    $(wildcard include/config/PROVE_RCU) \
    $(wildcard include/config/ARCH_WEAK_RELEASE_ACQUIRE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/context_tracking_irq.h \
    $(wildcard include/config/CONTEXT_TRACKING_IDLE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rcutree.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/maple_tree.h \
    $(wildcard include/config/MAPLE_RCU_DISABLED) \
    $(wildcard include/config/DEBUG_MAPLE_TREE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rwsem.h \
    $(wildcard include/config/RWSEM_SPIN_ON_OWNER) \
    $(wildcard include/config/DEBUG_RWSEMS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/osq_lock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/completion.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/swait.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/wait.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/wait.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/uprobes.h \
    $(wildcard include/config/UPROBES) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/page-flags-layout.h \
  include/generated/bounds.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/sparsemem.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/workqueue.h \
    $(wildcard include/config/DEBUG_OBJECTS_WORK) \
    $(wildcard include/config/FREEZER) \
    $(wildcard include/config/WQ_WATCHDOG) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/timer.h \
    $(wildcard include/config/DEBUG_OBJECTS_TIMERS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/ktime.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/jiffies.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/jiffies.h \
  include/generated/timeconst.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/vdso/ktime.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/timekeeping.h \
    $(wildcard include/config/GENERIC_CMOS_UPDATE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/clocksource_ids.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/debugobjects.h \
    $(wildcard include/config/DEBUG_OBJECTS) \
    $(wildcard include/config/DEBUG_OBJECTS_FREE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/seqlock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mutex.h \
    $(wildcard include/config/MUTEX_SPIN_ON_OWNER) \
    $(wildcard include/config/DEBUG_MUTEXES) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/debug_locks.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/percpu_counter.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/mmu.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kmod.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/umh.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/gfp.h \
    $(wildcard include/config/HIGHMEM) \
    $(wildcard include/config/ZONE_DMA) \
    $(wildcard include/config/ZONE_DMA32) \
    $(wildcard include/config/ZONE_DEVICE) \
    $(wildcard include/config/COMPACTION) \
    $(wildcard include/config/CONTIG_ALLOC) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mmzone.h \
    $(wildcard include/config/ARCH_FORCE_MAX_ORDER) \
    $(wildcard include/config/CMA) \
    $(wildcard include/config/MEMORY_ISOLATION) \
    $(wildcard include/config/ZSMALLOC) \
    $(wildcard include/config/UNACCEPTED_MEMORY) \
    $(wildcard include/config/LRU_GEN_STATS) \
    $(wildcard include/config/MEMORY_HOTPLUG) \
    $(wildcard include/config/MEMORY_FAILURE) \
    $(wildcard include/config/PAGE_EXTENSION) \
    $(wildcard include/config/DEFERRED_STRUCT_PAGE_INIT) \
    $(wildcard include/config/HAVE_MEMORYLESS_NODES) \
    $(wildcard include/config/SPARSEMEM_EXTREME) \
    $(wildcard include/config/HAVE_ARCH_PFN_VALID) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/list_nulls.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/nodemask.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/pageblock-flags.h \
    $(wildcard include/config/HUGETLB_PAGE_SIZE_VARIABLE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/page-flags.h \
    $(wildcard include/config/ARCH_USES_PG_UNCACHED) \
    $(wildcard include/config/PAGE_IDLE_FLAG) \
    $(wildcard include/config/ARCH_USES_PG_ARCH_X) \
    $(wildcard include/config/HUGETLB_PAGE_OPTIMIZE_VMEMMAP) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/local_lock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/local_lock_internal.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/memory_hotplug.h \
    $(wildcard include/config/HAVE_ARCH_NODEDATA_EXTENSION) \
    $(wildcard include/config/ARCH_HAS_ADD_PAGES) \
    $(wildcard include/config/MEMORY_HOTREMOVE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/notifier.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/srcu.h \
    $(wildcard include/config/TINY_SRCU) \
    $(wildcard include/config/NEED_SRCU_NMI_SAFE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rcu_segcblist.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/srcutree.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rcu_node_tree.h \
    $(wildcard include/config/RCU_FANOUT) \
    $(wildcard include/config/RCU_FANOUT_LEAF) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/topology.h \
    $(wildcard include/config/USE_PERCPU_NUMA_NODE_ID) \
    $(wildcard include/config/SCHED_SMT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/arch_topology.h \
    $(wildcard include/config/ACPI_CPPC_LIB) \
    $(wildcard include/config/GENERIC_ARCH_TOPOLOGY) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/topology.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/topology.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sysctl.h \
    $(wildcard include/config/SYSCTL) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/sysctl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/elf.h \
    $(wildcard include/config/ARCH_USE_GNU_PROPERTY) \
    $(wildcard include/config/ARCH_HAVE_ELF_PROT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/elf.h \
    $(wildcard include/config/COMPAT_VDSO) \
  arch/arm64/include/generated/asm/user.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/user.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/elf.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/elf-em.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/fs.h \
    $(wildcard include/config/READ_ONLY_THP_FOR_FS) \
    $(wildcard include/config/FS_POSIX_ACL) \
    $(wildcard include/config/SECURITY) \
    $(wildcard include/config/CGROUP_WRITEBACK) \
    $(wildcard include/config/IMA) \
    $(wildcard include/config/FILE_LOCKING) \
    $(wildcard include/config/FSNOTIFY) \
    $(wildcard include/config/FS_ENCRYPTION) \
    $(wildcard include/config/FS_VERITY) \
    $(wildcard include/config/EPOLL) \
    $(wildcard include/config/UNICODE) \
    $(wildcard include/config/QUOTA) \
    $(wildcard include/config/FS_DAX) \
    $(wildcard include/config/BLOCK) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/wait_bit.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kdev_t.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/kdev_t.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/dcache.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rculist.h \
    $(wildcard include/config/PROVE_RCU_LIST) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rculist_bl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/list_bl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/bit_spinlock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/lockref.h \
    $(wildcard include/config/ARCH_USE_CMPXCHG_LOCKREF) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/stringhash.h \
    $(wildcard include/config/DCACHE_WORD_ACCESS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/hash.h \
    $(wildcard include/config/HAVE_ARCH_HASH) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/path.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/list_lru.h \
    $(wildcard include/config/MEMCG_KMEM) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/shrinker.h \
    $(wildcard include/config/SHRINKER_DEBUG) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/xarray.h \
    $(wildcard include/config/XARRAY_MULTI) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/mm.h \
    $(wildcard include/config/MMU_LAZY_TLB_REFCOUNT) \
    $(wildcard include/config/ARCH_HAS_MEMBARRIER_CALLBACKS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched.h \
    $(wildcard include/config/VIRT_CPU_ACCOUNTING_NATIVE) \
    $(wildcard include/config/SCHED_INFO) \
    $(wildcard include/config/SCHEDSTATS) \
    $(wildcard include/config/SCHED_CORE) \
    $(wildcard include/config/FAIR_GROUP_SCHED) \
    $(wildcard include/config/RT_GROUP_SCHED) \
    $(wildcard include/config/RT_MUTEXES) \
    $(wildcard include/config/UCLAMP_TASK) \
    $(wildcard include/config/UCLAMP_BUCKETS_COUNT) \
    $(wildcard include/config/KMAP_LOCAL) \
    $(wildcard include/config/CGROUP_SCHED) \
    $(wildcard include/config/BLK_DEV_IO_TRACE) \
    $(wildcard include/config/COMPAT_BRK) \
    $(wildcard include/config/CGROUPS) \
    $(wildcard include/config/BLK_CGROUP) \
    $(wildcard include/config/PSI) \
    $(wildcard include/config/PAGE_OWNER) \
    $(wildcard include/config/EVENTFD) \
    $(wildcard include/config/CPU_SUP_INTEL) \
    $(wildcard include/config/TASK_DELAY_ACCT) \
    $(wildcard include/config/STACKPROTECTOR) \
    $(wildcard include/config/ARCH_HAS_SCALED_CPUTIME) \
    $(wildcard include/config/VIRT_CPU_ACCOUNTING_GEN) \
    $(wildcard include/config/POSIX_CPUTIMERS) \
    $(wildcard include/config/POSIX_CPU_TIMERS_TASK_WORK) \
    $(wildcard include/config/KEYS) \
    $(wildcard include/config/SYSVIPC) \
    $(wildcard include/config/DETECT_HUNG_TASK) \
    $(wildcard include/config/IO_URING) \
    $(wildcard include/config/AUDIT) \
    $(wildcard include/config/AUDITSYSCALL) \
    $(wildcard include/config/UBSAN) \
    $(wildcard include/config/UBSAN_TRAP) \
    $(wildcard include/config/TASK_XACCT) \
    $(wildcard include/config/CPUSETS) \
    $(wildcard include/config/X86_CPU_RESCTRL) \
    $(wildcard include/config/FUTEX) \
    $(wildcard include/config/PERF_EVENTS) \
    $(wildcard include/config/RSEQ) \
    $(wildcard include/config/FAULT_INJECTION) \
    $(wildcard include/config/LATENCYTOP) \
    $(wildcard include/config/FUNCTION_GRAPH_TRACER) \
    $(wildcard include/config/BCACHE) \
    $(wildcard include/config/BPF_SYSCALL) \
    $(wildcard include/config/GCC_PLUGIN_STACKLEAK) \
    $(wildcard include/config/X86_MCE) \
    $(wildcard include/config/KRETPROBES) \
    $(wildcard include/config/RETHOOK) \
    $(wildcard include/config/ARCH_HAS_PARANOID_L1D_FLUSH) \
    $(wildcard include/config/RV) \
    $(wildcard include/config/USER_EVENTS) \
    $(wildcard include/config/ARCH_TASK_STRUCT_ON_STACK) \
    $(wildcard include/config/PREEMPT_NONE) \
    $(wildcard include/config/PREEMPT_VOLUNTARY) \
    $(wildcard include/config/DEBUG_RSEQ) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/sched.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/pid.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sem.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/sem.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/ipc.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rhashtable-types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/ipc.h \
  arch/arm64/include/generated/uapi/asm/ipcbuf.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/ipcbuf.h \
  arch/arm64/include/generated/uapi/asm/sembuf.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/sembuf.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/shm.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/shm.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/hugetlb_encode.h \
  arch/arm64/include/generated/uapi/asm/shmbuf.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/shmbuf.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/shmparam.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/shmparam.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kmsan_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/plist.h \
    $(wildcard include/config/DEBUG_PLIST) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/hrtimer.h \
    $(wildcard include/config/HIGH_RES_TIMERS) \
    $(wildcard include/config/TIME_LOW_RES) \
    $(wildcard include/config/TIMERFD) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/hrtimer_defs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/timerqueue.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/seccomp.h \
    $(wildcard include/config/SECCOMP) \
    $(wildcard include/config/HAVE_ARCH_SECCOMP_FILTER) \
    $(wildcard include/config/SECCOMP_FILTER) \
    $(wildcard include/config/CHECKPOINT_RESTORE) \
    $(wildcard include/config/SECCOMP_CACHE_DEBUG) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/seccomp.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/resource.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/resource.h \
  arch/arm64/include/generated/uapi/asm/resource.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/resource.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/resource.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/latencytop.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/prio.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/signal_types.h \
    $(wildcard include/config/OLD_SIGACTION) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/signal.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/signal.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/signal.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/signal.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/signal.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/signal-defs.h \
  arch/arm64/include/generated/uapi/asm/siginfo.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/siginfo.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/syscall_user_dispatch.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/task_io_accounting.h \
    $(wildcard include/config/TASK_IO_ACCOUNTING) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/posix-timers.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/alarmtimer.h \
    $(wildcard include/config/RTC_CLASS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/rseq.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kcsan.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rv.h \
    $(wildcard include/config/RV_REACTORS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/livepatch_sched.h \
  arch/arm64/include/generated/asm/kmap_size.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/kmap_size.h \
    $(wildcard include/config/DEBUG_KMAP_LOCAL) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sync_core.h \
    $(wildcard include/config/ARCH_HAS_SYNC_CORE_BEFORE_USERMODE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/radix-tree.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/capability.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/capability.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/semaphore.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/fcntl.h \
    $(wildcard include/config/ARCH_32BIT_OFF_T) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/fcntl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/uapi/asm/fcntl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/fcntl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/openat2.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/migrate_mode.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/percpu-rwsem.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rcuwait.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/signal.h \
    $(wildcard include/config/SCHED_AUTOGROUP) \
    $(wildcard include/config/BSD_PROCESS_ACCT) \
    $(wildcard include/config/TASKSTATS) \
    $(wildcard include/config/STACK_GROWSUP) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/signal.h \
    $(wildcard include/config/DYNAMIC_SIGFRAME) \
    $(wildcard include/config/PROC_FS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/jobctl.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/task.h \
    $(wildcard include/config/HAVE_EXIT_THREAD) \
    $(wildcard include/config/ARCH_WANTS_DYNAMIC_TASK_STRUCT) \
    $(wildcard include/config/HAVE_ARCH_THREAD_STRUCT_WHITELIST) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/uaccess.h \
    $(wildcard include/config/ARCH_HAS_SUBPAGE_FAULTS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/fault-inject-usercopy.h \
    $(wildcard include/config/FAULT_INJECTION_USERCOPY) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/uaccess.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/kernel-pgtable.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/asm-extable.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/mte.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/extable.h \
    $(wildcard include/config/BPF_JIT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/access_ok.h \
    $(wildcard include/config/ALTERNATE_USER_ADDRESS_SPACE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/cred.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/key.h \
    $(wildcard include/config/KEY_NOTIFICATIONS) \
    $(wildcard include/config/NET) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/assoc_array.h \
    $(wildcard include/config/ASSOCIATIVE_ARRAY) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/user.h \
    $(wildcard include/config/VFIO_PCI_ZDEV_KVM) \
    $(wildcard include/config/IOMMUFD) \
    $(wildcard include/config/WATCH_QUEUE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/ratelimit.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rcu_sync.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/delayed_call.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/uuid.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/errseq.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/ioprio.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/rt.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/iocontext.h \
    $(wildcard include/config/BLK_ICQ) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/ioprio.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/fs_types.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mount.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mnt_idmapping.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/slab.h \
    $(wildcard include/config/DEBUG_SLAB) \
    $(wildcard include/config/SLUB_TINY) \
    $(wildcard include/config/FAILSLAB) \
    $(wildcard include/config/KFENCE) \
    $(wildcard include/config/SLAB) \
    $(wildcard include/config/SLUB) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/percpu-refcount.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kasan.h \
    $(wildcard include/config/KASAN_STACK) \
    $(wildcard include/config/KASAN_VMALLOC) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/fs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/quota.h \
    $(wildcard include/config/QUOTA_NETLINK_INTERFACE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/dqblk_xfs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/dqblk_v1.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/dqblk_v2.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/dqblk_qtree.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/projid.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/quota.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kobject.h \
    $(wildcard include/config/UEVENT_HELPER) \
    $(wildcard include/config/DEBUG_KOBJECT_RELEASE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sysfs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kernfs.h \
    $(wildcard include/config/KERNFS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/idr.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/kobject_ns.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/moduleparam.h \
    $(wildcard include/config/ALPHA) \
    $(wildcard include/config/IA64) \
    $(wildcard include/config/PPC64) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/rbtree_latch.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/error-injection.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/error-injection.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/tracepoint-defs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/dynamic_debug.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/module.h \
    $(wildcard include/config/DYNAMIC_FTRACE) \
    $(wildcard include/config/ARM64_ERRATUM_843419) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/module.h \
    $(wildcard include/config/HAVE_MOD_ARCH_SPECIFIC) \
    $(wildcard include/config/MODULES_USE_ELF_REL) \
    $(wildcard include/config/MODULES_USE_ELF_RELA) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/platform_device.h \
    $(wildcard include/config/HAS_IOMEM) \
    $(wildcard include/config/SUSPEND) \
    $(wildcard include/config/HIBERNATE_CALLBACKS) \
    $(wildcard include/config/PM_SLEEP) \
    $(wildcard include/config/SUPERH) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/device.h \
    $(wildcard include/config/GENERIC_MSI_IRQ) \
    $(wildcard include/config/ENERGY_MODEL) \
    $(wildcard include/config/PINCTRL) \
    $(wildcard include/config/DMA_OPS) \
    $(wildcard include/config/DMA_DECLARE_COHERENT) \
    $(wildcard include/config/DMA_CMA) \
    $(wildcard include/config/SWIOTLB) \
    $(wildcard include/config/SWIOTLB_DYNAMIC) \
    $(wildcard include/config/ARCH_HAS_SYNC_DMA_FOR_DEVICE) \
    $(wildcard include/config/ARCH_HAS_SYNC_DMA_FOR_CPU) \
    $(wildcard include/config/ARCH_HAS_SYNC_DMA_FOR_CPU_ALL) \
    $(wildcard include/config/DMA_OPS_BYPASS) \
    $(wildcard include/config/OF) \
    $(wildcard include/config/DEVTMPFS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/dev_printk.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/energy_model.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/cpufreq.h \
    $(wildcard include/config/CPU_FREQ) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/topology.h \
    $(wildcard include/config/SCHED_DEBUG) \
    $(wildcard include/config/SCHED_CLUSTER) \
    $(wildcard include/config/SCHED_MC) \
    $(wildcard include/config/CPU_FREQ_GOV_SCHEDUTIL) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/idle.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/sd_flags.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/ioport.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/klist.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/pm.h \
    $(wildcard include/config/VT_CONSOLE_SLEEP) \
    $(wildcard include/config/CXL_SUSPEND) \
    $(wildcard include/config/PM) \
    $(wildcard include/config/PM_CLK) \
    $(wildcard include/config/PM_GENERIC_DOMAINS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/device/bus.h \
    $(wildcard include/config/ACPI) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/device/class.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/device/driver.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/device.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/pm_wakeup.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/miscdevice.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/major.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/interrupt.h \
    $(wildcard include/config/IRQ_FORCED_THREADING) \
    $(wildcard include/config/GENERIC_IRQ_PROBE) \
    $(wildcard include/config/IRQ_TIMINGS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/irqreturn.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/hardirq.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/context_tracking_state.h \
    $(wildcard include/config/CONTEXT_TRACKING_USER) \
    $(wildcard include/config/CONTEXT_TRACKING) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/ftrace_irq.h \
    $(wildcard include/config/HWLAT_TRACER) \
    $(wildcard include/config/OSNOISE_TRACER) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/vtime.h \
    $(wildcard include/config/VIRT_CPU_ACCOUNTING) \
    $(wildcard include/config/IRQ_TIME_ACCOUNTING) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/hardirq.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/irq.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/irq.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/kvm_arm.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/esr.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/hardirq.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/irq.h \
    $(wildcard include/config/GENERIC_IRQ_EFFECTIVE_AFF_MASK) \
    $(wildcard include/config/GENERIC_IRQ_IPI) \
    $(wildcard include/config/IRQ_DOMAIN_HIERARCHY) \
    $(wildcard include/config/DEPRECATED_IRQ_CPU_ONOFFLINE) \
    $(wildcard include/config/GENERIC_IRQ_MIGRATION) \
    $(wildcard include/config/GENERIC_PENDING_IRQ) \
    $(wildcard include/config/HARDIRQS_SW_RESEND) \
    $(wildcard include/config/GENERIC_IRQ_LEGACY) \
    $(wildcard include/config/GENERIC_IRQ_MULTI_HANDLER) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/irqhandler.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/io.h \
    $(wildcard include/config/HAS_IOPORT_MAP) \
    $(wildcard include/config/PCI) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/io.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/pgtable.h \
    $(wildcard include/config/HIGHPTE) \
    $(wildcard include/config/ARCH_HAS_NONLEAF_PMD_YOUNG) \
    $(wildcard include/config/GUP_GET_PXX_LOW_HIGH) \
    $(wildcard include/config/ARCH_WANT_PMD_MKWRITE) \
    $(wildcard include/config/HAVE_ARCH_TRANSPARENT_HUGEPAGE_PUD) \
    $(wildcard include/config/HAVE_ARCH_SOFT_DIRTY) \
    $(wildcard include/config/ARCH_ENABLE_THP_MIGRATION) \
    $(wildcard include/config/ARCH_HAS_PTE_DEVMAP) \
    $(wildcard include/config/HAVE_ARCH_HUGE_VMAP) \
    $(wildcard include/config/X86_ESPFIX64) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/pgtable.h \
    $(wildcard include/config/PAGE_TABLE_CHECK) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/proc-fns.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/pgtable-prot.h \
    $(wildcard include/config/ARM64_BTI_KERNEL) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/tlbflush.h \
    $(wildcard include/config/ARM64_WORKAROUND_REPEAT_TLBI) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mmu_notifier.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mmap_lock.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/interval_tree.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/fixmap.h \
    $(wildcard include/config/ACPI_APEI_GHES) \
    $(wildcard include/config/ARM_SDE_INTERFACE) \
    $(wildcard include/config/UNMAP_KERNEL_AT_EL0) \
    $(wildcard include/config/RELOCATABLE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/fixmap.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/page_table_check.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/pgtable_uffd.h \
    $(wildcard include/config/HAVE_ARCH_USERFAULTFD_WP) \
  arch/arm64/include/generated/asm/early_ioremap.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/early_ioremap.h \
    $(wildcard include/config/GENERIC_EARLY_IOREMAP) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/io.h \
    $(wildcard include/config/GENERIC_IOMAP) \
    $(wildcard include/config/TRACE_MMIO_ACCESS) \
    $(wildcard include/config/GENERIC_IOREMAP) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/pci_iomap.h \
    $(wildcard include/config/NO_GENERIC_PCI_IOPORT_MAP) \
    $(wildcard include/config/GENERIC_PCI_IOMAP) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/logic_pio.h \
    $(wildcard include/config/INDIRECT_PIO) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/fwnode.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/vmalloc.h \
    $(wildcard include/config/HAVE_ARCH_HUGE_VMALLOC) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/arch/arm64/include/asm/vmalloc.h \
    $(wildcard include/config/PTDUMP_DEBUGFS) \
  arch/arm64/include/generated/asm/irq_regs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/irq_regs.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/irqdesc.h \
    $(wildcard include/config/GENERIC_IRQ_DEBUGFS) \
    $(wildcard include/config/SPARSE_IRQ) \
    $(wildcard include/config/IRQ_DOMAIN) \
  arch/arm64/include/generated/asm/hw_irq.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/asm-generic/hw_irq.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/poll.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/poll.h \
  arch/arm64/include/generated/uapi/asm/poll.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/asm-generic/poll.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/eventpoll.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mm.h \
    $(wildcard include/config/HAVE_ARCH_MMAP_RND_BITS) \
    $(wildcard include/config/HAVE_ARCH_MMAP_RND_COMPAT_BITS) \
    $(wildcard include/config/MEM_SOFT_DIRTY) \
    $(wildcard include/config/ARCH_USES_HIGH_VMA_FLAGS) \
    $(wildcard include/config/ARCH_HAS_PKEYS) \
    $(wildcard include/config/PPC) \
    $(wildcard include/config/X86_USER_SHADOW_STACK) \
    $(wildcard include/config/X86) \
    $(wildcard include/config/PARISC) \
    $(wildcard include/config/SPARC64) \
    $(wildcard include/config/HAVE_ARCH_USERFAULTFD_MINOR) \
    $(wildcard include/config/SHMEM) \
    $(wildcard include/config/MIGRATION) \
    $(wildcard include/config/ARCH_HAS_PTE_SPECIAL) \
    $(wildcard include/config/DEBUG_VM_RB) \
    $(wildcard include/config/PAGE_POISONING) \
    $(wildcard include/config/INIT_ON_ALLOC_DEFAULT_ON) \
    $(wildcard include/config/INIT_ON_FREE_DEFAULT_ON) \
    $(wildcard include/config/DEBUG_PAGEALLOC) \
    $(wildcard include/config/ARCH_WANT_OPTIMIZE_DAX_VMEMMAP) \
    $(wildcard include/config/HUGETLBFS) \
    $(wildcard include/config/MAPPING_DIRTY_HELPERS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/range.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/page_ext.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/stacktrace.h \
    $(wildcard include/config/ARCH_STACKWALK) \
    $(wildcard include/config/STACKTRACE) \
    $(wildcard include/config/HAVE_RELIABLE_STACKTRACE) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/stackdepot.h \
    $(wildcard include/config/STACKDEPOT_ALWAYS_INIT) \
    $(wildcard include/config/STACKDEPOT) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/page_ref.h \
    $(wildcard include/config/DEBUG_PAGE_REF) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/memremap.h \
    $(wildcard include/config/DEVICE_PRIVATE) \
    $(wildcard include/config/PCI_P2PDMA) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/huge_mm.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/sched/coredump.h \
    $(wildcard include/config/CORE_DUMP_DEFAULT_ELF_HEADERS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/vmstat.h \
    $(wildcard include/config/VM_EVENT_COUNTERS) \
    $(wildcard include/config/DEBUG_TLBFLUSH) \
    $(wildcard include/config/PER_VMA_LOCK_STATS) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/vm_event_item.h \
    $(wildcard include/config/MEMORY_BALLOON) \
    $(wildcard include/config/BALLOON_COMPACTION) \
    $(wildcard include/config/ZSWAP) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/of.h \
    $(wildcard include/config/OF_DYNAMIC) \
    $(wildcard include/config/SPARC) \
    $(wildcard include/config/OF_PROMTREE) \
    $(wildcard include/config/OF_KOBJ) \
    $(wildcard include/config/OF_NUMA) \
    $(wildcard include/config/OF_OVERLAY) \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/mod_devicetable.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/mei.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/uapi/linux/mei_uuid.h \
  /home/hatch/workspace/envs/linux-svc/linux-6.6.58/include/linux/property.h \
  /home/hatch/workspace/tinyc-integrate-0520/service-image/src/../../freestanding-include/tinycsvc-proto.h \
  /home/hatch/workspace/tinyc-integrate-0520/service-image/src/../../freestanding-include/tinycsvc-peer.h \
  /home/hatch/workspace/tinyc-integrate-0520/service-image/src/../../freestanding-include/tinycsvc-pipe.h \

/home/hatch/workspace/tinyc-integrate-0520/service-image/src/tinycsvc.o: $(deps_/home/hatch/workspace/tinyc-integrate-0520/service-image/src/tinycsvc.o)

$(deps_/home/hatch/workspace/tinyc-integrate-0520/service-image/src/tinycsvc.o):
