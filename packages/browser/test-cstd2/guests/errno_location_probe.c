/* The errno accessor under its glibc name: <errno.h>'s errno
 * is a macro over __errno_location, and code that declares and
 * calls that function directly — the form glibc's own consumers
 * use — must link and land on the same cell. The declaration
 * below comes before <errno.h> on purpose: the name must stand
 * on its own, and the two declarations must coexist. perror
 * and strerror report the same cell (the runner checks the
 * perror text). */
#include <stdio.h>
#include <string.h>

extern int *__errno_location (void);

#include <errno.h>
#include "guest_check.h"

int main(void) {
  /* A shim failure lands in the cell, read back through the
   * function called by name. */
  FILE *f = fopen("/no-such-dir/nope.txt", "r");
  CK("direct_fopen_fails", f == NULL);
  CK("direct_reads_shim_code", *__errno_location() == ENOENT);
  /* The macro and the function are one cell, in both
   * directions, at one address. */
  CK("same_cell_address", __errno_location() == &errno);
  errno = EINVAL;
  CK("macro_store_direct_read", *__errno_location() == EINVAL);
  *__errno_location() = ENOENT;
  CK("direct_store_macro_read", errno == ENOENT);
  /* strerror reports the cell's value; perror does too (the
   * runner checks its text). */
  CK("strerror_of_cell",
     strcmp(strerror(errno), "No such file or directory") == 0);
  *__errno_location() = EINVAL;
  perror("locprobe");
  DONE();
}
