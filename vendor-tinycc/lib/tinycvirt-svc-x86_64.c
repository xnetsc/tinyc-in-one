/* tinycvirt-svc-x86_64.c - the service machine, x86_64.
 *
 * The service component's machine half is implemented on
 * aarch64 in this build (see tinycvirt-svc-aarch64.c).  The
 * x86_64 machine is not implemented: VT-x carries no
 * equivalent of the aarch64 build's SMMU-mediated assignment
 * path in this build (the passthrough surface's DMA bind
 * reports the same gap), so the machine start reports
 * TINYCVIRT_SVC_E_UNSUPPORTED by name rather than offering
 * a lesser service.  The portable client (tinycvirt-svc.c)
 * and the whole surface of tinycvirt-svc.h are present; only
 * the machine behind them is missing here.
 */
#include "tinycvirt-svc-int.h"

int tinycvirt_svc_machine_start(const void *image,
                                unsigned long image_size)
{
    (void)image;
    (void)image_size;
    return TINYCVIRT_SVC_E_UNSUPPORTED;
}

void tinycvirt_svc_machine_stop(void)
{
}

int tinycvirt_svc_machine_alive(void)
{
    return 0;
}

int tinycvirt_svc_machine_pump(unsigned long budget_exits)
{
    (void)budget_exits;
    return -1;
}

void tinycvirt_svc_machine_doorbell(void)
{
}

volatile uint8_t *tinycvirt_svc_machine_window(void)
{
    return 0;
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    *exits = 0;
    *doorbells = 0;
}
