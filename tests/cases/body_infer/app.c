#define module app
#define import (wrap)
#include "mod.h"
int app_run(int *out) { out[0] = wrap_go(float)(2.5f); return 1; }
