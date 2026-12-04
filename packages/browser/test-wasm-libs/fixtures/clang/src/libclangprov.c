/* Provider of a clang needed pair: exports a function and a
 * data variable the consumer binds through GOT.mem. */
__attribute__((visibility("default"))) int shared_counter = 100;
static int hidden_base = 5;

__attribute__((visibility("default")))
int prov_add(int x) { return x + hidden_base; }

__attribute__((visibility("default")))
int *prov_counter_addr(void) { return &shared_counter; }
