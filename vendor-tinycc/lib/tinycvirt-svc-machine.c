/* tinycvirt-svc-machine.c - the service machine, seat
 * dispatch.
 *
 * The platform archive carries every seat's service
 * machine: the nested machine (tinycvirt-svc-<arch>.c),
 * the co-resident peer machine (tinycvirt-svc-peer-<arch>.c)
 * and, on aarch64, the single-CPU co-kernel machine
 * (tinycvirt-svc-peer1-aarch64.c).  All three implement the
 * same internal contract (tinycvirt-svc-int.h) under the
 * same names, and an archive resolves a name to the first
 * member that defines it - so linked from the archive, the
 * seat of a program would be decided by member order, not
 * by the machine the program actually booted on.  The
 * dist build therefore compiles the per-seat units into
 * the archive under seat-suffixed names
 * (tinycvirt_svc_machine_*_nested / _peer / _peer1) and
 * this unit - the only archive member exporting the
 * contract names - routes each call to the machine of
 * the seat the boot handoff describes:
 *
 *   a partition descriptor in the handoff is a co-resident
 *   seat: the peer machine, except on aarch64 when the
 *   descriptor's ledger carries the co-kernel pipe page,
 *   which is the peer1 seat.  No descriptor is the nested
 *   seat.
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

SVC_SEAT_PROTOS(nested);
SVC_SEAT_PROTOS(peer);
#if defined(TINYCPLAT_ARCH_AARCH64)
SVC_SEAT_PROTOS(peer1);
#endif

enum svc_seat {
    SVC_SEAT_NONE = 0,
    SVC_SEAT_NESTED,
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
    return SVC_SEAT_NESTED;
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
        rc = tinycvirt_svc_machine_start_nested(image, image_size);
        break;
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
        tinycvirt_svc_machine_stop_nested();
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
        return tinycvirt_svc_machine_alive_nested();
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
        return tinycvirt_svc_machine_pump_nested(budget_exits);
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
        tinycvirt_svc_machine_doorbell_nested();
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
        return tinycvirt_svc_machine_window_nested();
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
        tinycvirt_svc_machine_stats_nested(exits, doorbells);
        break;
    }
}
