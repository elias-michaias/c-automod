#define module operand
#include "mod.h"

int operand_sum(int n)
{
  int a = n + ({ int t = n; t * 2; });
  return a + ({ char c = 1; c; }) * 3;
}

int operand_twice(int n)
{
  int k = 0;
  k = k + ({ int u = n;
             u + 1; });
  return k;
}
