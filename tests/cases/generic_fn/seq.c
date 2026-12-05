#define module seq
#include "mod.h"

struct seq { int len; int items[4]; };

int seq_cap(void) { return 4; }
