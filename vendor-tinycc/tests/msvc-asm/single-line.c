/* Single-line form, one-line block, empty block, trailing comment,
   and a block in dead code (never assembled). */
extern int printf(const char *, ...);
int main(void)
{
    int x = 1;
    __asm mov x, 41
    __asm inc x
    printf("%d\n", x);
    if (x != 42)
        return 1;
    __asm { nop }
    __asm {
    }
    __asm mov x, 5 ; set x to five
    if (0) {
        __asm { badinsn zzz }
    }
    printf("%d\n", x);
    return x == 5 ? 0 : 1;
}
