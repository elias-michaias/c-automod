#define module num
#include "mod.h"

/* a file of the module with no generic function: it's compiled as it is, and calls the module's generic ones */
long num_plain_max(void) { return max_of(long)(7, 11) + quad(long)(1); }
