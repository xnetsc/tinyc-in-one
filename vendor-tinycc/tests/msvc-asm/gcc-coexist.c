/* The two faces in one file: GCC extended asm keeps its AT&T
   syntax and semantics, the MSVC-style face keeps its own. */
extern int printf(const char *, ...);
static int via_gcc(int x)
{
    int y;
    __asm__("addl $5, %0" : "=a" (y) : "a" (x));
    return y;
}
static int via_ms(int x)
{
    int y = x;
    __asm {
        mov eax, y
        add eax, 5
        mov y, eax
    }
    return y;
}
int main(void)
{
    int a = via_gcc(37), b = via_ms(37);
    __asm__ volatile ("nop");
    printf("%d %d\n", a, b);
    return (a == 42 && b == 42) ? 0 : 1;
}
