/* Negative case: a libc-only call.  There is no C library on
   a cpu-only target, so the link must fail, naming the missing
   symbol.  The probe symbol has to be one no shipped face
   provides: the stdio family (printf and kin) is the platform
   library's own face since round 151 - it lives in
   libtinycplat.a, which every flat link joins by default, and
   a bare printf in main links by design.  getenv is libc-only:
   a cpu-only target has no process environment, and no
   platform face provides it.  (Declared by hand: the probe
   needs no header, only the call.) */
char *getenv(const char *);

int main(void)
{
    return getenv("x") != 0;
}
