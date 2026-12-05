/* Calling a C function from a block; shifts, neg, imul. */
extern int printf(const char *, ...);
static int gfun(void) { return 42; }
int main(void)
{
    int v = 6, w = 0;
    __asm {
        mov ecx, v
        shl ecx, 3
        mov eax, ecx
        neg eax
        add eax, 54
        imul eax, eax, 2
        mov w, eax
        call gfun
        mov v, eax
    }
    printf("%d %d\n", w, v);
    return (w == 12 && v == 42) ? 0 : 1;
}
