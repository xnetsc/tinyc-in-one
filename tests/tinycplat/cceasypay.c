/* cceasypay.c - the realm guest for the round-170 convenience
 * leg: realmpay's shape (RSI_VERSION, one host call,
 * PSCI_CPU_OFF) plus the measurement contract of the
 * convenience face (tinycplat-cc.h): the realm reads its own
 * initial measurement with RSI_MEASUREMENT_READ (index 0)
 * and places the eight result words in the host call's
 * gprs[4..11], where the convenience run copies them into
 * the handle.  The host compares them against the same
 * image built and run a second time through the lower
 * face's hand-driven sequence: the measurements must agree
 * byte for byte.
 *
 * No library, no statics, no division (as realmpay). */

extern void rp_call(unsigned long io[8]);

#define RSI_VERSION_FID          0xC4000190u
#define RSI_MEASUREMENT_READ_FID 0xC4000192u
#define RSI_HOST_CALL_FID        0xC4000199u
#define PSCI_CPU_OFF_FID         0x84000002u

#define HC_BASE 0x3000u
#define HC_MARKER 0x5253494F4Bull /* "RSIOK" */

int main(void)
{
    unsigned long io[8];
    unsigned long meas[8];
    volatile unsigned long *hc =
        (volatile unsigned long *)HC_BASE;
    int i;

    for (i = 0; i < 8; i++)
        io[i] = 0;
    io[0] = RSI_VERSION_FID;
    io[1] = (1ul << 16) | 1ul; /* requested RSI revision: 1.1 */
    rp_call(io);

    hc[0] = 0x165;      /* imm */
    hc[1] = io[0];      /* gprs[0]: RSI_VERSION status */
    hc[2] = io[1];      /* gprs[1]: lower revision */
    hc[3] = io[2];      /* gprs[2]: higher revision */
    hc[4] = HC_MARKER;  /* gprs[3]: marker */

    for (i = 0; i < 8; i++)
        io[i] = 0;
    io[0] = RSI_MEASUREMENT_READ_FID;
    io[1] = 0;          /* index 0: the initial measurement */
    rp_call(io);
    /* The result words ride x1..; with the SHA-256 algorithm
     * the measurement is four words (x1..x4) and the manager
     * clears the remaining result slots, so the contract's
     * words 5..8 are zero. */
    for (i = 0; i < 8; i++)
        meas[i] = (i < 4) ? io[1 + i] : 0;

    for (i = 0; i < 8; i++)
        hc[5 + i] = meas[i]; /* gprs[4..11]: the measurement */

    for (i = 0; i < 8; i++)
        io[i] = 0;
    io[0] = RSI_HOST_CALL_FID;
    io[1] = HC_BASE;
    rp_call(io);

    for (i = 0; i < 8; i++)
        io[i] = 0;
    io[0] = PSCI_CPU_OFF_FID;
    rp_call(io);

    for (;;) { }
    return 0;
}
