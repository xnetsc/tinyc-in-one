extern int printf(const char*, ...);
int main(void) {
    int a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, sum = 0;
    int i;
    for (i = 0; i < 10; i++) {
        asm {
            mov eax, a
            add eax, b
            add eax, c
            add eax, d
            add eax, e
            add eax, f
            add eax, g
            add eax, h
            add sum, eax
        }
        __asm__("nop");
        __asm__ {
            inc a
        }
    }
    printf("%d %d\n", sum, a);
    return (sum == 405 && a == 11) ? 0 : 1;
}
