/* Negative case: a libc call.  There is no C library on a
   cpu-only target, so the link must fail, naming the missing
   symbol.  (Declared by hand: the freestanding header set has
   no stdio.h either, which is the same refusal one step
   earlier for programs that include it.) */
int printf(const char *, ...);

int main(void)
{
    return printf("x");
}
