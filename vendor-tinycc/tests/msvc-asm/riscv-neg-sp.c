/* sp is the snapshot machinery's own register on riscv64. */
int f(int x) { int r = x; __asm { addi sp, sp, 8 } return r; }
