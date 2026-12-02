#define module main
#define import (app, only_pt)
#include "mod.h"
#include <stdio.h>
int main(void) { printf("%d\n", app_run() + only_pt_run()); return 0; }
