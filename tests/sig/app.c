#define module app
#define import (IntOrd)
#include "mod.h"
int app_run(void) { IntOrd_t a = 1, b = 2; return IntOrd_compare(&a, &b); }
