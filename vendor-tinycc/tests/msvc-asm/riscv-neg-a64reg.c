/* An AArch64 register name fed to the riscv64 face. */
int f(int x) { int r = x; __asm { add r, r, w0 } return r; }
