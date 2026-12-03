/* The resolver error number in glibc's form: <netdb.h>'s
 * h_errno is a macro over __h_errno_location, and code that
 * declares and calls that function directly — the form
 * glibc's own consumers use — must link and land on the same
 * cell. hstrerror carries glibc's texts verbatim, and herror
 * reports the same cell (the runner checks the herror text).
 * The declaration below comes before <netdb.h> on purpose:
 * the name must stand on its own, and the two declarations
 * must coexist. */
#include <stdio.h>
#include <string.h>

extern int *__h_errno_location (void);

#include <netdb.h>
#include "guest_check.h"

int main(void) {
  /* The published values. */
  CK("const_values", HOST_NOT_FOUND == 1 && TRY_AGAIN == 2 &&
     NO_RECOVERY == 3 && NO_DATA == 4 && NO_ADDRESS == NO_DATA &&
     NETDB_INTERNAL == -1 && NETDB_SUCCESS == 0);
  /* The macro and the function are one cell, in both
   * directions, at one address. */
  h_errno = HOST_NOT_FOUND;
  CK("macro_readback", h_errno == HOST_NOT_FOUND);
  CK("same_cell_address", __h_errno_location() == &h_errno);
  CK("direct_reads_macro_store", *__h_errno_location() == HOST_NOT_FOUND);
  *__h_errno_location() = TRY_AGAIN;
  CK("macro_reads_direct_store", h_errno == TRY_AGAIN);
  /* glibc's resolver texts, verbatim. */
  CK("hstrerror_internal",
     strcmp(hstrerror(NETDB_INTERNAL), "Resolver internal error") == 0);
  CK("hstrerror_success",
     strcmp(hstrerror(NETDB_SUCCESS), "Resolver Error 0 (no error)") == 0);
  CK("hstrerror_not_found",
     strcmp(hstrerror(HOST_NOT_FOUND), "Unknown host") == 0);
  CK("hstrerror_try_again",
     strcmp(hstrerror(TRY_AGAIN), "Host name lookup failure") == 0);
  CK("hstrerror_no_recovery",
     strcmp(hstrerror(NO_RECOVERY), "Unknown server error") == 0);
  CK("hstrerror_no_data",
     strcmp(hstrerror(NO_DATA), "No address associated with name") == 0);
  CK("hstrerror_unknown",
     strcmp(hstrerror(99), "Unknown resolver error") == 0);
  /* herror reports the cell (the runner checks its text). */
  h_errno = HOST_NOT_FOUND;
  herror("herrprobe");
  DONE();
}
