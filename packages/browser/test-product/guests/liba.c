/* Chain middle: a -shared product whose needed list declares
 * libb.tinyc.js. */
extern int b_value(void);

int a_value(void) { return b_value() + 2; }
