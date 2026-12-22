/* The other object of the module; no debugging symbols. */
extern int common;
static int calls;
const char names[] = "abc";

int helper(int n, const char *s)
{
    calls++;
    return s ? s[n] + common : names[n & 3];
}
