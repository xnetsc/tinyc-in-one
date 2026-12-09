/* biz.c - the business program of the acceptance runs'
 * test container image.  It stands in for a user's business
 * workload: it is not part of the boot image, it arrives
 * inside the container image on the verified root, and the
 * in-image container runtime (ccrun) starts it after the
 * checker has verified the image's hash.
 *
 * What it prints is what the acceptance runs check: that
 * it runs as PID 1 of a fresh PID namespace (the runtime
 * made it the container's init), under the container's own
 * hostname, and that the filesystem it sees is the
 * container image's own (the /biz-id file exists only
 * inside the image). */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(void)
{
    char host[128] = "?";
    char id[128] = "";
    FILE *f;

    gethostname(host, sizeof host);
    f = fopen("/biz-id", "r");
    if (f) {
        if (fgets(id, sizeof id, f))
            id[strcspn(id, "\r\n")] = 0;
        fclose(f);
    }
    printf("CCBIZ: hello from container pid=%d host=%s id=%s\n",
           getpid(), host, id[0] ? id : "missing");
    fflush(stdout);
    return 0;
}
