/* Parameter battery probe: the call precedes the definition,
   so the compiler warns about an implicit declaration unless
   warnings are disabled. */
int main(void) { return param_impl_fn(); }
int param_impl_fn(void) { return 3; }
