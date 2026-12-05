/* tinycplat internal hooks: the interface between the common
 * core (tinycplat.c) and the per-architecture translation
 * units.  Not part of the user-facing surface in tinycplat.h.
 */
#ifndef TINYCPLAT_INTERNAL_H
#define TINYCPLAT_INTERNAL_H

#include "tinycplat.h"

/* dispatch core, defined by the common core, called by the
 * per-architecture dispatchers the glue enters */
int  __tinycplat_common_irq(int irq, struct tinycplat_regs *frame);
int  __tinycplat_common_exc(enum tinycplat_exc_reason reason,
                            struct tinycplat_regs *frame);
void __tinycplat_exc_default(enum tinycplat_exc_reason reason,
                             struct tinycplat_regs *frame);
int  __tinycplat_tick(int irq, struct tinycplat_regs *frame, void *ctx);
const char *__tinycplat_reason_name(enum tinycplat_exc_reason reason);

/* hooks the architecture provides to the common core */
void __tinycplat_timer_rearm(void);
void __tinycplat_dump_arch(struct tinycplat_regs *frame);

/* per-architecture dispatchers, entered from the glue */
#if defined(TINYCPLAT_ARCH_X86_64)
void __tinycplat_x86_dispatch(struct tinycplat_regs *frame);
#elif defined(TINYCPLAT_ARCH_AARCH64)
void __tinycplat_a64_dispatch(struct tinycplat_regs *frame, int kind);
#elif defined(TINYCPLAT_ARCH_RISCV64)
void __tinycplat_rv_dispatch(struct tinycplat_regs *frame);
#endif

#endif /* TINYCPLAT_INTERNAL_H */
