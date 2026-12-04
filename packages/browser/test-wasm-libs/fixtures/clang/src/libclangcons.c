/* Consumer of the clang needed pair: its dylink.0 NEEDED list
 * names libclangprov.wasm; the data reference goes through
 * GOT.mem, the function calls are plain env imports. */
extern int shared_counter;
int prov_add(int);
int *prov_counter_addr(void);

__attribute__((visibility("default")))
int cons_read(void) { return shared_counter; }

__attribute__((visibility("default")))
int cons_via_ptr(void) { return *prov_counter_addr(); }

__attribute__((visibility("default")))
int cons_call(int x) { return prov_add(x); }

__attribute__((visibility("default")))
int cons_addr_match(void) { return &shared_counter == prov_counter_addr(); }
