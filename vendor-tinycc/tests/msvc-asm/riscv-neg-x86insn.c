/* x86 instruction text fed to the riscv64 face. */
int f(int x) { int r = x; __asm { mov eax, r } return r; }
