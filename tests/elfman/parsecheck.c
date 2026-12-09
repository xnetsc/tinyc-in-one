/* parsecheck.c - feed a manifest assembled with the
 * elfman fragment through the round-159 checker's own
 * parsing and verification code (sev-boot/checker.c).
 *
 * The checker translation unit is compiled alongside
 * this harness with only mechanical visibility changes
 * (see run_tests.sh: leading "static" removed, main
 * renamed); every line of its parse and hash logic is
 * the shipped code.  This harness chroots into a
 * directory laid out the way the checker finds at boot -
 * /manifest at the top, the root filesystem under
 * /newroot - and calls load_manifest() and
 * verify_root() directly.  The checker's fail() ends in
 * reboot(); the definition below interposes and turns
 * it into exit code 43, so a manifest the checker
 * refuses is a test failure with the checker's own
 * "SEVCHK: FAIL ..." line on stdout.
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

extern void load_manifest(void);
extern void verify_root(void);

/* interposed: the checker's stop-the-machine call */
int reboot(int howto)
{
    (void)howto;
    fflush(NULL);
    _exit(43);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: parsecheck <chroot-dir>\n");
        return 2;
    }
    if (chroot(argv[1]) != 0) {
        perror("chroot");
        return 2;
    }
    if (chdir("/") != 0) {
        perror("chdir");
        return 2;
    }
    load_manifest();
    verify_root();
    printf("PARSECHECK: manifest accepted and verified\n");
    return 0;
}
