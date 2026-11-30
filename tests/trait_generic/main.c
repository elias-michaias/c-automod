#define module run
#define import (app, only)
#include "mod.h"
#include <stdio.h>
int main(void) { printf("%d %d\n", app_run(), only_len()); return 0; }
