#define module run
#define import (app)
#include "mod.h"
#include <stdio.h>
int main(void){ int o[1]; app_run(o); printf("%d\n", o[0]); return 0; }
