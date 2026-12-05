/* An AArch64 block fed to the x86_64 target must not assemble. */
int main(void)
{
    __asm {
        mov x0, 1
        add x0, x0, 2
    }
    return 0;
}
