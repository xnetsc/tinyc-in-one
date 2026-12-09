/* Parameter battery probe: 1 when char is unsigned, else 0. */
int main(void) { return (char)-1 > 0 ? 1 : 0; }
