/* RISC-V text fed to the aarch64 face. */
int f(int x) { int r = x; __asm { addi r, r, 1 } return r; }
