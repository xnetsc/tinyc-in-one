/* secmon-fake.s - the vector table of the homemade minimal
 * secure component for the secmon mechanism pre-proof.  The
 * component speaks the same monitor contract as OP-TEE: an
 * init entry (a C function in secmon.c) that reports
 * ENTRY_DONE with this table's address, and runtime entries
 * at the table's slots - the yield slot at offset 0, the fast
 * slot at offset 4 - each a single branch, exactly the shape
 * OP-TEE's own vector table has.  The handlers behind the
 * branches are C functions in secmon.c; the table is all the
 * assembly the component needs.
 */
    .text

    .align 2048             /* VBAR_EL1 alignment */
    .globl fake_vectors
fake_vectors:
    b fake_spin             /* +0: yield (std) entry */
    b fake_fast_handler     /* +4: fast entry */
    b fake_spin             /* cpu_on */
    b fake_spin             /* cpu_off */
    b fake_spin             /* cpu_resume */
    b fake_spin             /* cpu_suspend */
    b fake_spin             /* fiq */
    b fake_spin             /* system_off */
    b fake_spin             /* system_reset */

    .globl fake_spin
fake_spin:
    b fake_spin
