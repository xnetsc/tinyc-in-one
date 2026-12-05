/* An executable-posture product with no main: linked
 * -rdynamic, so its identity is dual — it loads as a library
 * and answers fortytwo(), but a run has no entry to enter
 * and must be refused naming the missing main. */
int fortytwo(void) { return 42; }
