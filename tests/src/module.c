/* A module with small and other data, commons and debugging symbols. */
struct {
    const char *name;
    unsigned short version;
} Module = {"sample_mod", 0x0102};

extern int _gp;
extern char _ftext[], etext[], end[];
extern int helper(int, const char *);

int counter = 5;
int common;
static short table[6] = {1, 2, 3};
int *where = &counter;
static char space[100];
double ratio = 1.5;

int start(int argc, char **argv)
{
    switch (argc) {
    case 0: counter = 1; break;
    case 1: counter += table[1]; break;
    case 2: common = 7; break;
    case 3: counter = helper(argc, "three"); break;
    case 4: space[argc] = 4; break;
    default: counter = end - _ftext;
    }
    return argc ? helper(*where, argv[0]) : (int)&_gp;
}

int other_entry(void)
{
    return etext - _ftext + common;
}
