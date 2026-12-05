/* A RISC-V instruction/register pair must not assemble. */
int main(void)
{
    __asm {
        addi a0, a0, 1
    }
    return 0;
}
