/* movzx/movsx between sizes, and a bare 64-bit variable move. */
extern int printf(const char *, ...);
int main(void)
{
    char c = -1;
    short s = -2;
    long big = 0;
    int a = 0, b = 0;
    __asm {
        movsx eax, c
        mov a, eax
        movzx eax, c
        mov b, eax
        movsx rax, s
        mov big, rax
    }
    printf("%d %d %ld\n", a, b, big);
    return (a == -1 && b == 255 && big == -2) ? 0 : 1;
}
