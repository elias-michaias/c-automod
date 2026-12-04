#include <stdio.h>
#define module run
#define import (nest)
#include "mod.h"

int main(void)
{
  printf("%d %d %d %d %d\n", nest_outer(4), nest_elif(-1), nest_elif(10), nest_elif(3), nest_elif(6));
  return 0;
}
