/* AT&T text inside the MSVC-style face is not retried with the
   other syntax: it is an error. */
int main(void)
{
    __asm {
        movl $1, %eax
    }
    return 0;
}
