#define module run
#define import (pt)
#include "mod.h"
#include <stdio.h>
int main(void) { printf("%d\n", pt_sum(make_pt(2, 5))); return 0; }
