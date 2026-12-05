/* -nostdlib negative case: another function is defined ahead
   of the user entry, so 'main' is not at the image base and
   the link must fail, naming the misplacement - the entry
   point of a flat image is its first byte, never a symbol the
   loader would have to look up. */
int helper(void)
{
    return 7;
}

int main(void)
{
    return helper();
}
