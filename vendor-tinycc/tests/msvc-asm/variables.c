/* Parameters, array elements, and default operand sizes taken
   from the C type of the variable. */
extern int printf(const char *, ...);
static int f(int p)
{
    int r;
    __asm {
        mov eax, p
        add eax, 5
        mov r, eax
    }
    return r;
}
int main(void)
{
    int arr[4] = { 0, 0, 0, 0 };
    unsigned char c = 0;
    short s = 0;
    __asm {
        mov DWORD PTR [arr+8], 77
        mov BYTE PTR [arr+1], 3
        mov c, 65
        mov s, 0x1234
        mov eax, 'A'
        add eax, 0x10
        mov DWORD PTR [arr+12], eax
    }
    printf("%d %d %d %d %d\n", arr[2], arr[0], c, s, arr[3]);
    return (arr[2] == 77 && arr[0] == 0x300 && c == 65 && s == 0x1234
            && arr[3] == 81 && f(37) == 42) ? 0 : 1;
}
