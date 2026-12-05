/* An unknown name in the aarch64 face. */
int f(int x) { int r = x; __asm { add r, r, nosuchvar } return r; }
