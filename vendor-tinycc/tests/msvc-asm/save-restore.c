/* A block that writes non-volatile registers: the compiler saves
   and restores them around the block, C values are unaffected. */
extern int printf(const char *, ...);
int main(void)
{
    int a = 111, b = 222, c;
    __asm {
        mov rbx, 999
        mov r12, 888
        mov rsi, 777
        mov rdi, 666
    }
    c = a + b;
    printf("%d %d %d\n", a, b, c);
    return (a == 111 && b == 222 && c == 333) ? 0 : 1;
}
