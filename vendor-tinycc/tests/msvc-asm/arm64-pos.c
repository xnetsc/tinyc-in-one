/* aarch64 positives for the MSVC-style face: the snapshot model.
   Block form and single-line form, locals and globals, snapshot
   store-back, block-local labels, a call out of the block, the
   register the text names being kept out of the snapshot pool,
   and a pointer snapshot walking an array.  Each function returns
   nonzero on a mismatch. */
extern int printf(const char *, ...);
int g = 100;
int garr[4] = { 10, 20, 30, 40 };
enum Color { RED = 3, GREEN = 5 };

static int twice(int x)
{
    int r = x;
    __asm { add r, r, r }
    return r == 42 ? 0 : 1;
}

static int dcarry(double d, int x)
{
    /* this target's assembler implements no FP instruction, so
       a double snapshot can only be carried through the block;
       the load and the store-back must preserve it exactly */
    double keep = d;
    int r = x;
    __asm {
        mov keep, keep
        add r, r, r
    }
    return (keep == 42.5 && r == 42) ? 0 : 1;
}

static int helper(int x) { return x + 1; }
static int with_call(int v)
{
    int r = v;
    __asm {
        mov w0, r
        bl helper
        mov r, w0
    }
    return r == 42 ? 0 : 1;
}

static int avoid(void)
{
    /* the block names x19 itself, so the snapshots of v and out
       must be allocated elsewhere */
    int v = 41, out = 0;
    __asm {
        mov x19, 99
        add v, v, 1
        mov out, x19
    }
    return (v == 42 && out == 99) ? 0 : 1;
}

static int addr_case(void)
{
    int *base = garr;
    int total = 0, i = 0, four = 4;
    __asm {
        b cond
    body:
        ldr w16, [base]
        add total, total, w16
        add base, base, 4
        add i, i, 1
    cond:
        subs wzr, i, four
        blt body
    }
    return total == 100 ? 0 : 1;
}

static int enum_case(void)
{
    int r = 0;
    __asm {
        add r, r, GREEN
        add r, r, RED
    }
    return r == 8 ? 0 : 1;
}

static int global_case(void)
{
    __asm {
        add g, g, 1
    }
    return g == 101 ? 0 : 1;
}

int main(void)
{
    int fails = 0;
    fails += twice(21);
    fails += dcarry(42.5, 21);
    fails += with_call(41);
    fails += avoid();
    fails += addr_case();
    fails += enum_case();
    fails += global_case();
    if (!fails)
        printf("arm64-pos-ok\n");
    return fails;
}
