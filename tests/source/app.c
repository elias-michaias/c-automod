#define module app
#define import (vec)
#include "mod.h"
int app_run(void) { vec(int) a = {{0}, 0}; vec_int_push(&a, 1); vec_int_push(&a, 2); return vec_int_size(&a) + vec_int_len2(&a); }
