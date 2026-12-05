/* riscv64 positives for the MSVC-style face: the snapshot model.
   Freestanding: the exit code is the number of failed cases, and
   a clean run prints its marker through a raw write syscall.
   Block form and single-line form, locals and globals, snapshot
   store-back, block-local labels, a call out of the block, the
   register the text names being kept out of the snapshot pool,
   an array name standing for its address, FP arithmetic, and
   the snapshot aliasing rule stated by the last case. */
static void sys_exit(int code)
{
    __asm__ volatile("mv a0, %0\n\tli a7, 93\n\tecall" :: "r"(code));
    __builtin_unreachable();
}
static void sys_write(int fd, const char *buf, unsigned long len)
{
    __asm__ volatile("mv a0, %0\n\tmv a1, %1\n\tmv a2, %2\n\tli a7, 64\n\tecall"
                     :: "r"(fd), "r"(buf), "r"(len) : "memory");
}
static void say(const char *s) { int n = 0; while (s[n]) n++; sys_write(1, s, n); }

int garr[4] = { 10, 20, 30, 40 };
int g = 100;
enum Color { RED = 3, GREEN = 5 };

static int twice(int x)
{
    int r = x;
    __asm { add r, r, r }
    return r == 42 ? 0 : 1;
}

static double dscale(double d)
{
    double two = 2.0, r = d;
    __asm {
        fadd.d r, r, two
    }
    return r == 42.0 ? 0 : 1;
}

static float fscale(float f)
{
    float two = 2.0f, r = f;
    __asm {
        fmul.s r, r, two
    }
    return r == 42.0f ? 0 : 1;
}

static int helper(int x) { return x + 1; }
static int with_call(int v)
{
    int r = v;
    __asm {
        mv a0, r
        call helper
        mv r, a0
    }
    return r == 42 ? 0 : 1;
}

static int avoid(void)
{
    /* the block names s2 itself, so the snapshots of v and out
       must be allocated elsewhere */
    int v = 41, out = 0;
    __asm {
        li s2, 99
        addi v, v, 1
        mv out, s2
    }
    return (v == 42 && out == 99) ? 0 : 1;
}

static int addr_case(void)
{
    int *base = garr;
    int total = 0, i = 0, four = 4;
    __asm {
        j cond
    body:
        lw t0, 0(base)
        add total, total, t0
        addi base, base, 4
        addi i, i, 1
    cond:
        bne i, four, body
    }
    return total == 100 ? 0 : 1;
}

static int arrmov(void)
{
    /* an array name in a value context stands for its address:
       the snapshot register holds it */
    int r = 0;
    __asm {
        mv t0, garr
        lw r, 0(t0)
    }
    return r == 10 ? 0 : 1;
}

static int enum_case(void)
{
    int r = 0;
    __asm {
        addi r, r, GREEN
        addi r, r, RED
    }
    return r == 8 ? 0 : 1;
}

static int global_case(void)
{
    __asm {
        addi g, g, 1
    }
    return g == 101 ? 0 : 1;
}

static int alias_case(void)
{
    /* the snapshot model, stated plainly: a store through a
       pointer inside the block writes the snapshot value it is
       given (the old one), it does not update the snapshot; the
       store-back at block exit then writes the snapshot home */
    int v = 10;
    int *p = &v;
    __asm {
        sw v, 0(p)
        addi v, v, 5
    }
    return v == 15 ? 0 : 1;
}

void _start(void)
{
    int fails = 0;
    fails += twice(21);
    fails += dscale(40.0);
    fails += fscale(21.0f);
    fails += with_call(41);
    fails += avoid();
    fails += addr_case();
    fails += arrmov();
    fails += enum_case();
    fails += global_case();
    fails += alias_case();
    if (!fails)
        say("riscv-pos-ok\n");
    sys_exit(fails);
}
