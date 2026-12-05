/* Labels inside a block, jumps, and a backward jump to a label
   defined by an earlier block in the same function. */
extern int printf(const char *, ...);
int main(void)
{
    int i = 0, sum = 0, x = 0;
    __asm {
        xor ecx, ecx        ; counter
        xor edx, edx        ; sum
    again:
        inc ecx
        add edx, ecx
        cmp ecx, 10
        jl again
        mov i, ecx
        mov sum, edx
    }
    if (i != 10 || sum != 55)
        return 1;
    __asm {
    top:
        inc x
    }
    if (x < 3) {
        __asm {
            jmp top
        }
    }
    printf("%d %d %d\n", i, sum, x);
    return x == 3 ? 0 : 1;
}
