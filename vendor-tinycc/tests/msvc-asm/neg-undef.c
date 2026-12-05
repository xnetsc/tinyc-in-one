/* An undefined name is a compile error that names it. */
int main(void)
{
    __asm {
        mov eax, nosuchvar
    }
    return 0;
}
