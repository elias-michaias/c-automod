#define module main
#define import (app, vec)
#include "mod.h"
#include <stdio.h>
int main(void) { struct vec v = {0}; pop(&v); printf("%d\n", app_run()); return 0; }
