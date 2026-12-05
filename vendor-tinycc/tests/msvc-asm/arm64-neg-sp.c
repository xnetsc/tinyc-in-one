/* sp is the snapshot machinery's own register on aarch64. */
int f(int x) { int r = x; __asm { mov sp, r } return r; }
