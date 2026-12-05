/* Negative case: no user entry.  The link must fail, naming
   the missing 'main' - the start shim calls it and a flat image
   has no other entry point. */
int helper(void)
{
    return 1;
}
