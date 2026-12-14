/* snapdef.c - the default-decision leg of the snapshot
 * suite: this program registers no boot-decision callback,
 * so with a snapshot recorded on the service's disk the
 * first stage must still take the full boot (the settled
 * rule: no callback, always the full boot), and the
 * service must come up READY and serve.
 */
#include <stdio.h>
#include "tinycplat.h"
#include "tinycvirt.h"
#include "tinycvirt-svc.h"

static int fail(int code)
{
    tinycplat_puts("SNAP-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

#define REQUIRE(cond, code) \
    do { if (!(cond)) return fail(code); } while (0)

int main(void)
{
    FILE *f;
    int c;

    tinycplat_console_bringup(NULL);
    tinycplat_puts("SNAPDEF-BOOT\n");

    /* no options at all: defaults, and no callback */
    REQUIRE(tinycvirt_svc_enable(NULL) == 0, 20);
    REQUIRE(tinycvirt_svc_state() == TINYCPLAT_STDIO_SVC_READY,
            21);
    tinycvirt_svc_bind_stdio();

    /* the file the snapshot run wrote is served by the
     * fully-booted service */
    f = fopen("/SNAPFILE.TXT", "r");
    REQUIRE(f != NULL, 22);
    c = fgetc(f);
    REQUIRE(c == 'S', 23);
    REQUIRE(fclose(f) == 0, 24);

    tinycplat_puts("SNAP-DEFAULT-OK\n");
    return 0;
}
