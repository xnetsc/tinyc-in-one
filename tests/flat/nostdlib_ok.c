/* -nostdlib positive case: no start shim is linked, so the
   user entry itself must be the first code in the image - it
   is the first function defined in the first (only) file.
   Returns 7. */
int helper(void);

int main(void)
{
    return helper();
}

int helper(void)
{
    return 7;
}
