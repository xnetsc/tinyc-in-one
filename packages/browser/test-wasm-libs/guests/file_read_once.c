/* One read of the shared file, for the instance-attached
 * read-through case (round 131): two processes of one
 * instance run this guest in turn; the first retrieves
 * /rt-shared.txt from the instance's base directory into
 * the instance's virtual FS, the second reads that local
 * copy (the host asserts exactly one hit in total). */
#include <stdio.h>
#include <string.h>
#include "guest_check.h"

int main(void) {
  char buf[128];
  FILE *f = fopen("/rt-shared.txt", "r");
  CK("shared file opens", f != NULL);
  size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
  if (f) fclose(f);
  buf[n] = '\0';
  CK("shared content", strcmp(buf, "shared-remote-content") == 0);
  DONE();
}
