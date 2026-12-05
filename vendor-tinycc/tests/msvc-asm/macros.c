extern int printf(const char*, ...);
#define INCX __asm { inc x }
#define SETX(v) __asm mov x, v
int main(void) {
    int x = 0;
    INCX;
    SETX(41);
    INCX;
    printf("%d\n", x);
    return x == 42 ? 0 : 1;
}
