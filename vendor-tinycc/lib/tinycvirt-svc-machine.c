/* tinycvirt-svc-machine.c - the service machine, seat
 * dispatch.
 *
 * The service Linux is co-resident, never a guest: the
 * entry stub partitions the machine by the deployment's
 * partition plan and starts the service beside the flat
 * program, on its own CPUs and memory, before the program
 * runs.  There is no seat in which the framework runs the
 * service as this program's virtual machine, and this
 * archive carries no machine for one.
 *
 * The platform archive therefore carries only the
 * co-resident seats' machines: the peer machine
 * (tinycvirt-svc-peer-<arch>.c) and, on aarch64, the
 * single-CPU co-kernel machine (tinycvirt-svc-peer1-
 * aarch64.c).  Both implement the same internal contract
 * (tinycvirt-svc-int.h) under the same names, and an
 * archive resolves a name to the first member that defines
 * it - so linked from the archive, the seat of a program
 * would be decided by member order, not by the machine
 * the program actually booted on.  The dist build
 * therefore compiles the per-seat units into the archive
 * under seat-suffixed names (tinycvirt_svc_machine_*_peer
 * / _peer1) and this unit - the only archive member
 * exporting the contract names - routes each call to the
 * machine of the seat the boot handoff describes:
 *
 *   a partition descriptor in the handoff is the peer
 *   seat, except on aarch64 when the descriptor's ledger
 *   carries the co-kernel pipe page, which is the peer1
 *   seat.  No descriptor is no seat: machine_start fails
 *   by name, and the remaining calls answer as a machine
 *   that is not there (not alive, pump spent, no window).
 *   Nothing falls back to a guest seat, because there is
 *   none to fall back to.
 *
 * The seat is picked at machine_start and remembered for
 * the machine's life; the remaining calls route to the
 * started machine (before any start they route by the
 * same handoff test).  Routing only: each per-seat
 * machine keeps its own seat checks and its own named
 * errors, and a machine asked to start in a seat that is
 * not its own still answers for itself.
 */
#include "tinycvirt-svc-int.h"
#include "tinycplat.h"
#include "tinycsvc-peer.h"
#include "tinycsvc-pipe.h"

/* the per-seat entry points, under the suffixed names the
 * dist build archives them with */
#define SVC_SEAT_PROTOS(SFX)                                              \
    int  tinycvirt_svc_machine_start_##SFX(const void *image,             \
                                           unsigned long image_size);     \
    void tinycvirt_svc_machine_stop_##SFX(void);                          \
    int  tinycvirt_svc_machine_alive_##SFX(void);                         \
    int  tinycvirt_svc_machine_pump_##SFX(unsigned long budget_exits);    \
    void tinycvirt_svc_machine_doorbell_##SFX(void);                      \
    volatile uint8_t *tinycvirt_svc_machine_window_##SFX(void);           \
    void tinycvirt_svc_machine_stats_##SFX(uint64_t *exits,               \
                                           uint64_t *doorbells)

SVC_SEAT_PROTOS(peer);
#if defined(TINYCPLAT_ARCH_AARCH64)
SVC_SEAT_PROTOS(peer1);
#endif

enum svc_seat {
    SVC_SEAT_NONE = 0,
    SVC_SEAT_PEER,
    SVC_SEAT_PEER1
};

static enum svc_seat svc_started;

static enum svc_seat svc_handoff_seat(void)
{
    const struct tinycplat_bootinfo *bi = tinycplat_bootinfo();

    if (bi && bi->peer_desc) {
#if defined(TINYCPLAT_ARCH_AARCH64)
        const struct tinycplat_peer_desc *d =
            (const struct tinycplat_peer_desc *)
            (unsigned long)bi->peer_desc;
        if (d->magic == TINYCPLAT_PEER_DESC_MAGIC) {
            const volatile struct tinycpipe_page *pp =
                (const volatile struct tinycpipe_page *)
                (unsigned long)(d->ledger_pa + TINYCPIPE_PAGE_OFF);
            if (pp->magic == TINYCPIPE_MAGIC)
                return SVC_SEAT_PEER1;
        }
#endif
        return SVC_SEAT_PEER;
    }
    return SVC_SEAT_NONE;
}

static enum svc_seat svc_seat(void)
{
    return svc_started ? svc_started : svc_handoff_seat();
}

int tinycvirt_svc_machine_start(const void *image,
                                unsigned long image_size)
{
    enum svc_seat s = svc_handoff_seat();
    int rc;

    switch (s) {
    case SVC_SEAT_PEER:
        rc = tinycvirt_svc_machine_start_peer(image, image_size);
        break;
#if defined(TINYCPLAT_ARCH_AARCH64)
    case SVC_SEAT_PEER1:
        rc = tinycvirt_svc_machine_start_peer1(image, image_size);
        break;
#endif
    default:
        /* no partition descriptor in the handoff: this
         * program was not booted in the co-resident seat,
         * and there is no other seat.  Say what is missing
         * and how it gets there, in the boot files' own
         * terms; the return code stays the machine-readable
         * form. */
        tinycplat_puts("tinycsvc: the boot handoff carries "
            "no partition descriptor, so this program was "
            "not booted with a co-resident service Linux "
            "beside it.  The deployment unit for a program "
            "that uses the service is the program plus the "
            "peer service image and its partition plan "
            "(peerplan) placed beside it; the entry stub "
            "partitions the machine by that plan and starts "
            "the service on its own CPUs and memory before "
            "the program runs.  Boot it that way (the UEFI "
            "stub with the plan beside the payload does "
            "this).  The service is never run as this "
            "program's guest, so there is no other seat to "
            "start here.\n");
        return TINYCVIRT_SVC_E_UNSUPPORTED;
    }
    if (rc == 0)
        svc_started = s;
    return rc;
}

void tinycvirt_svc_machine_stop(void)
{
    switch (svc_seat()) {
    case SVC_SEAT_PEER:
        tinycvirt_svc_machine_stop_peer();
        break;
#if defined(TINYCPLAT_ARCH_AARCH64)
    case SVC_SEAT_PEER1:
        tinycvirt_svc_machine_stop_peer1();
        break;
#endif
    default:
        break;
    }
    svc_started = SVC_SEAT_NONE;
}

int tinycvirt_svc_machine_alive(void)
{
    switch (svc_seat()) {
    case SVC_SEAT_PEER:
        return tinycvirt_svc_machine_alive_peer();
#if defined(TINYCPLAT_ARCH_AARCH64)
    case SVC_SEAT_PEER1:
        return tinycvirt_svc_machine_alive_peer1();
#endif
    default:
        return 0;
    }
}

int tinycvirt_svc_machine_pump(unsigned long budget_exits)
{
    switch (svc_seat()) {
    case SVC_SEAT_PEER:
        return tinycvirt_svc_machine_pump_peer(budget_exits);
#if defined(TINYCPLAT_ARCH_AARCH64)
    case SVC_SEAT_PEER1:
        return tinycvirt_svc_machine_pump_peer1(budget_exits);
#endif
    default:
        return -1;
    }
}

void tinycvirt_svc_machine_doorbell(void)
{
    switch (svc_seat()) {
    case SVC_SEAT_PEER:
        tinycvirt_svc_machine_doorbell_peer();
        break;
#if defined(TINYCPLAT_ARCH_AARCH64)
    case SVC_SEAT_PEER1:
        tinycvirt_svc_machine_doorbell_peer1();
        break;
#endif
    default:
        break;
    }
}

volatile uint8_t *tinycvirt_svc_machine_window(void)
{
    switch (svc_seat()) {
    case SVC_SEAT_PEER:
        return tinycvirt_svc_machine_window_peer();
#if defined(TINYCPLAT_ARCH_AARCH64)
    case SVC_SEAT_PEER1:
        return tinycvirt_svc_machine_window_peer1();
#endif
    default:
        return 0;
    }
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    switch (svc_seat()) {
    case SVC_SEAT_PEER:
        tinycvirt_svc_machine_stats_peer(exits, doorbells);
        break;
#if defined(TINYCPLAT_ARCH_AARCH64)
    case SVC_SEAT_PEER1:
        tinycvirt_svc_machine_stats_peer1(exits, doorbells);
        break;
#endif
    default:
        *exits = 0;
        *doorbells = 0;
        break;
    }
}
