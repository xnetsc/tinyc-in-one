/* A shared mnemonic with a foreign register must not assemble. */
int main(void)
{
    __asm {
        mov eax, w1
    }
    return 0;
}
