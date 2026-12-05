/* An AArch64 store with AArch64 registers must not assemble. */
int main(void)
{
    int x = 0;
    __asm {
        str w1, [x0]
    }
    return x;
}
