/* test-bigframe.c - a single function whose frame (128 KiB) is
   twice the default 64 KiB guest C stack.  Called with the
   default stack size it traps (the frame underflows the stack);
   linked with -Wl,-stack=262144 or -Wl,-z,stack-size=262144 it
   runs and returns 462. */
static unsigned char seed = 7;		/* .data */
static char bss_buf[4096];		/* .bss */
const char tag[] = "bigframe";		/* .rodata */

int big_frame(void)
{
    char buf[131072];
    int i, sum = 0;
    for (i = 0; i < 131072; i++)
        buf[i] = (char)(i * 31 + seed);
    for (i = 0; i < 131072; i += 4096)
        sum += (unsigned char)buf[i];	/* 32 samples, each 7 */
    bss_buf[0] = buf[12345];		/* (12345*31+7) & 0xff = 238 */
    return sum + (unsigned char)bss_buf[0];	/* 224 + 238 = 462 */
}
