#include <stdio.h>
#define module run
#define import (cond)
#include "mod.h"

int main(void)
{
  int three = 3;
  printf("%d %d %d %d %d %d %d %d\n", cond_and(&three), cond_and((int *) 0), cond_or(0), cond_or(2),
         cond_pick(1, 5), cond_pick(0, 5), cond_else(0, 4), cond_else(1, 4));
  return 0;
}
