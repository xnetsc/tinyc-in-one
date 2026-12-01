/* test-bigframe.c - a single function whose frame (2 MiB) is
   twice the default 1 MiB guest C stack.  Called with the
   default stack size it traps (the frame underflows the stack);
   linked with -Wl,-stack=4194304 or -Wl,-z,stack-size=4194304 it
   runs and returns 462. */
static unsigned char seed = 7;		/* .data */
static char bss_buf[4096];		/* .bss */
const char tag[] = "bigframe";		/* .rodata */

int big_frame(void)
{
    char buf[2097152];
    int i, sum = 0;
    for (i = 0; i < 2097152; i++)
        buf[i] = (char)(i * 31 + seed);
    for (i = 0; i < 2097152; i += 65536)
        sum += (unsigned char)buf[i];	/* 32 samples, each 7 */
    bss_buf[0] = buf[12345];		/* (12345*31+7) & 0xff = 238 */
    return sum + (unsigned char)bss_buf[0];	/* 224 + 238 = 462 */
}
