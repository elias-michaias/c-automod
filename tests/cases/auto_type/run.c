#define module run
#define import (app)
#include "mod.h"
#include <stdio.h>
int main(void){ int o[2]; app_run(o); printf("%d %d\n", o[0], o[1]); return 0; }
