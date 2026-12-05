/* x86 register text fed to the aarch64 face. */
int f(int x) { int r = x; __asm { mov eax, r } return r; }
