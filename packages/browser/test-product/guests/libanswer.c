/* A user side library for the dlopen case: built -shared and
 * placed beside the dlopen product by the test script (it is
 * the user's own library, so it stays a side file — the
 * product's code opens it by name at run time). */
int answer(void) {
  return 42;
}
