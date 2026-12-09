/* realmpay.c - the realm guest for the round-165 CCA leg:
 * the smallest realm payload that proves the realm really
 * ran under the resident RMM.  It is linked at IPA 0 as a
 * flat image of four granules (code first, the host-call
 * structure and the stack in the last granule) and entered
 * by the RMM at the image base.
 *
 * What it does, in order:
 *   - RSI_VERSION, requesting revision 1.1, the highest the
 *     resident RMM implements;
 *   - one RSI_HOST_CALL whose structure carries the RSI
 *     status and both version words back to the host, plus
 *     a marker constant - the host reads them out of the
 *     REC exit block, which is the only channel a realm has;
 *   - PSCI_CPU_OFF, which the RMM reflects to the host as a
 *     PSCI exit - the realm's normal way to end.
 *
 * No library, no statics (nothing zeroes .bss in here), no
 * division: the whole program is these three SMCs.
 */

extern void rp_call(unsigned long io[8]);

#define RSI_VERSION_FID   0xC4000190u
#define RSI_HOST_CALL_FID 0xC4000199u
#define PSCI_CPU_OFF_FID  0x84000002u

/* The host-call structure lives at the base of the last
 * granule; the stack grows down from the image top towards
 * it and never gets near. */
#define HC_BASE 0x3000u
#define HC_MARKER 0x5253494F4Bull /* "RSIOK" */

int main(void)
{
    unsigned long io[8];
    volatile unsigned long *hc =
        (volatile unsigned long *)HC_BASE;
    int i;

    for (i = 0; i < 8; i++)
        io[i] = 0;
    io[0] = RSI_VERSION_FID;
    io[1] = (1ul << 16) | 1ul; /* requested RSI revision: 1.1 */
    rp_call(io);

    /* struct rsi_host_call: imm (32-bit) at offset 0, the
     * gprs array at offset 8.  The RMM copies both into the
     * REC exit block the host reads. */
    hc[0] = 0x165;      /* imm: this leg's marker */
    hc[1] = io[0];      /* gprs[0]: RSI_VERSION status */
    hc[2] = io[1];      /* gprs[1]: lower revision */
    hc[3] = io[2];      /* gprs[2]: higher revision */
    hc[4] = HC_MARKER;  /* gprs[3]: marker */

    for (i = 0; i < 8; i++)
        io[i] = 0;
    io[0] = RSI_HOST_CALL_FID;
    io[1] = HC_BASE;
    rp_call(io);

    /* Resumed when the host re-entered the REC to complete
     * the host call.  End with PSCI_CPU_OFF. */
    for (i = 0; i < 8; i++)
        io[i] = 0;
    io[0] = PSCI_CPU_OFF_FID;
    rp_call(io);

    for (;;) { }
    return 0;
}
