/* riscv64 differential probe: argument passing at the
   register/stack boundary.  A stack slot always carries the
   full promoted value of its argument; a caller that copies
   only the argument type's own bytes into the slot leaves the
   rest of the slot stale, and a reader that takes the slot at
   face width (any va_arg reader, printf included) sees the
   residue.  The calls below put many sub-word integer
   arguments into stack slots at once so the residue cannot
   hide, with int64 varargs and fixed parameters as controls. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>

static void sumv(int named, ...)
{
    va_list ap;
    int i;
    (void)named;
    va_start(ap, named);
    for (i = 0; i < 12; i++)
        printf("d%d=%llx\n", i, (unsigned long long)va_arg(ap, int64_t));
    va_end(ap);
}

static void narrow(int named, int also_named, ...)
{
    va_list ap;
    int i;
    (void)named;
    (void)also_named;
    va_start(ap, also_named);
    for (i = 0; i < 12; i++)
        printf("n%d=%x\n", i, (unsigned)va_arg(ap, int));
    va_end(ap);
}

static void fixed10(int64_t p0, int64_t p1, int64_t p2, int64_t p3,
                    int64_t p4, int64_t p5, int64_t p6, int64_t p7,
                    int64_t p8, int64_t p9)
{
    printf("p8=%llx p9=%llx\n", (unsigned long long)p8,
           (unsigned long long)p9);
}

int main(void)
{
    unsigned char r1[4] = {0x75, 0x08, 0x06, 0x02};
    unsigned char r2[4] = {0x2d, 0x14, 0x20, 0x60};
    int z = 0;

    /* fourteen narrow varargs behind one named argument: the
       last eight travel in stack slots.  The nested memcmp
       call keeps the earlier arguments live across a call
       while they are being set up. */
    printf("v=%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x i=%d z=%d\n",
           r1[0], r1[1], r1[2], r1[3], r2[0], r2[1], r2[2], r2[3],
           (unsigned char)0x71, (signed char)-1, (short)-2,
           (unsigned short)0xFFFF, 111, 222,
           memcmp(r1, r2, sizeof(r1)) == 0, z);

    /* narrow varargs read back as promoted int behind two
       named arguments; signed values must arrive
       sign-extended in their slots */
    narrow(0, 0, (signed char)-1, (signed char)-128, (short)-2,
           (unsigned char)0xFF, (unsigned short)0xFFFF, 111, 222,
           (signed char)-64, (short)-300, (int)0x80000001,
           (unsigned char)0x42, (short)0x1234);

    /* int64 varargs across the register/stack boundary */
    sumv(0, (int64_t)0x41, (int64_t)0x42, (int64_t)0x43, (int64_t)0x44,
            (int64_t)0x45, (int64_t)0x46, (int64_t)0x47, (int64_t)0x48,
            (int64_t)0x49, (int64_t)0x4a, (int64_t)0x4b, (int64_t)0x4c);

    /* fixed-parameter control: p8/p9 travel in stack slots */
    fixed10(0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a);
    return 0;
}
