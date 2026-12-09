/* tinycsvc-peer-riscv64-stub.h - the contract between the
 * riscv64 peer seat's entry stub and the flat side's peer
 * resource surface (tinycsvc-peer-riscv64.c).
 *
 * On riscv64 there is no firmware hand-off comparable to
 * the aarch64 seat's UEFI + PSCI pair: the entry stub is
 * the machine's M-mode firmware.  It partitions the
 * machine, starts the service kernel in S-mode on its
 * boot hart, stays resident as that kernel's SBI, and
 * parks every hart it is not using in a mailbox loop.
 * A hart changes hands through the mailbox below: the
 * releasing side fills a slot, the parked hart's stub
 * loop consumes it.  The service side releases through
 * SBI HSM (the stub's ecall handler writes the slot); the
 * flat side writes the slot itself when it takes a freed
 * hart for its own worker, and the worker gives the hart
 * back by jumping to the park address the stub published
 * in the slot.
 *
 * The mailbox page sits at a fixed address inside the
 * stub's reserved span - a property of this seat's entry
 * stub, the same kind of constant as the CLINT base the
 * platform layer defaults to - and the partition plan
 * (tinycsvc-peer.h) reserves that span: the service
 * device tree marks it reserved, and neither operating
 * system allocates over it.
 */
#ifndef TINYCSVC_PEER_RISCV64_STUB_H
#define TINYCSVC_PEER_RISCV64_STUB_H

#include <stdint.h>

/* the stub's reserved span at the RAM base, and the
 * fixed addresses inside and beside it */
#define PEER_STUB_BASE        0x80000000ull
#define PEER_STUB_SPAN        0x200000ull   /* 2 MiB */
#define PEER_STUB_MAILBOX_PA  0x80100000ull /* one page */
#define PEER_STUB_PLAN_PA     0x80110000ull /* the harness
    places peerplan-riscv64.bin here, the svcimg beside
    the payload at PEER_STUB_SVCIMG_PA */
#define PEER_STUB_SVCIMG_PA   0x99000000ull

/* release modes in a mailbox slot */
#define PEER_STUB_MODE_NONE   0u
#define PEER_STUB_MODE_S      1u /* enter in S-mode (the
    service kernel: entry = kernel entry, arg = its boot
    data block) */
#define PEER_STUB_MODE_M      2u /* enter in M-mode (the
    flat side's worker: entry = its trampoline, arg = its
    context struct) */

struct tinycsvc_peer_stub_slot {
    volatile uint64_t entry;    /* the released hart's
                                 * entry address */
    volatile uint64_t arg;      /* its first argument
                                 * (S: the hart id travels
                                 * in a0 by the boot
                                 * protocol, this is a1;
                                 * M: the worker context) */
    volatile uint32_t mode;     /* PEER_STUB_MODE_* */
    volatile uint32_t flag;     /* 0 = idle, 1 = a release
                                 * is pending; the parked
                                 * hart's stub loop clears
                                 * it as it consumes */
    uint64_t park_addr;         /* written by the stub at
                                 * boot: the address a
                                 * released hart's owner
                                 * jumps to in order to
                                 * hand the hart back */
    uint64_t reserved[4];
};

#define PEER_STUB_SLOTS 8   /* one per hart, by hart id */

static inline volatile struct tinycsvc_peer_stub_slot *
tinycsvc_peer_stub_slot(unsigned hart)
{
    return (volatile struct tinycsvc_peer_stub_slot *)
        (unsigned long)(PEER_STUB_MAILBOX_PA
                        + hart * sizeof(
                            struct tinycsvc_peer_stub_slot));
}

#endif /* TINYCSVC_PEER_RISCV64_STUB_H */
