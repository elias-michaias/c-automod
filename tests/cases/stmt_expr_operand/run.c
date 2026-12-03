#include <stdio.h>
#define module run
#define import (operand)
#include "mod.h"

int main(void)
{
  printf("%d %d\n", operand_sum(4), operand_twice(4));
  return 0;
}
