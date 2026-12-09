/* Parameter battery probe: 11 under -std=c11, 99 by default. */
#if __STDC_VERSION__ >= 201112L
int main(void) { return 11; }
#else
int main(void) { return 99; }
#endif
