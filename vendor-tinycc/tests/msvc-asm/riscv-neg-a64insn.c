/* AArch64 instruction text fed to the riscv64 face. */
int f(int x) { int r = x; __asm { ldr r, [x0] } return r; }
