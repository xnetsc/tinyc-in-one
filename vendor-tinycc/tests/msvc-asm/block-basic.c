/* Block form: locals and globals are memory operands by name. */
extern int printf(const char *, ...);
int g = 7;
static int add_g(int x)
{
    int y = x;
    __asm {
        mov eax, y
        add eax, g
        mov y, eax
        inc g
    }
    return y;
}
int main(void)
{
    int r = add_g(35);
    printf("%d %d\n", r, g);
    return (r == 42 && g == 8) ? 0 : 1;
}
