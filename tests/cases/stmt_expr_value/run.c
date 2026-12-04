#include <stdio.h>
#define module run
#define import (value)
#include "mod.h"

int main(void)
{
  int m = -4;
  printf("%d %d %d\n", value_pair(3), value_guard(&m), value_guard(&(int){7}));
  return 0;
}
