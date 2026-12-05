/* An FP snapshot cannot cross a call: no call-saved FP register. */
double g(double d) { return d; }
int f(void)
{
    double d = 1.5;
    __asm {
        mov d, d
        bl g
    }
    return 0;
}
