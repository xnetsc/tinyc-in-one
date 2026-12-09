/* Parameter battery probe: the result is the value of the
   PARAM_VALUE macro, so -D/-U decide what the image returns. */
#ifndef PARAM_VALUE
#define PARAM_VALUE 0
#endif
int main(void) { return PARAM_VALUE; }
