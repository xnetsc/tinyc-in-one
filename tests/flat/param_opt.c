/* Parameter battery probe: 1 when __OPTIMIZE__ is defined. */
#ifdef __OPTIMIZE__
int main(void) { return 1; }
#else
int main(void) { return 0; }
#endif
