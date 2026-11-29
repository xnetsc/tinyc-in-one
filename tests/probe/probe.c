/* Standard matrix probe: an ordinary hosted program. Every
 * host body compiles it for every target; the product is then
 * executed on its target platform and its output asserted.
 * The printed value is computed at run time, so a matching
 * line proves the product actually ran. */
#include <stdio.h>

int main(void)
{
    int s = 0;
    int i;
    for (i = 1; i <= 10; i++)
        s += i;
    printf("tinyc-probe %d\n", s);
    return 0;
}
