/* Explicit PTR sizes, lea, and 64-bit moves through a global. */
extern int printf(const char *, ...);
static long big;
int main(void)
{
    int x = 0;
    __asm {
        mov DWORD PTR [x], 0x11223344
        mov BYTE PTR [x], 0xFF
        mov rax, 0x0102030405060708
        mov QWORD PTR [big], rax
        lea rax, x
        mov ecx, DWORD PTR [rax]
        mov x, ecx
    }
    printf("%x %lx\n", x, big);
    return (x == 0x112233FF && big == 0x0102030405060708L) ? 0 : 1;
}
