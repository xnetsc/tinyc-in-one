/* fake-init.c - acceptance equipment for the measured boot
 * chain (round 159): a program planted as /init on the test
 * root filesystem.  A boot path that honoured the root's own
 * init would run it; the measured chain must not - the
 * checker runs only the agent its manifest names.  If this
 * marker ever appears in an acceptance log, the chain failed
 * its entry test. */
#include <stdio.h>
#include <sys/reboot.h>
#include <unistd.h>

int main(void)
{
    printf("FAKE-INIT-RAN\n");
    fflush(stdout);
    sync();
    reboot(RB_POWER_OFF);
    return 0;
}
