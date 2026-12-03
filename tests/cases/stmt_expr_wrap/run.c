#include <stdio.h>
#define module run
#define import (wrap)
#include "mod.h"

int main(void)
{
  printf("%d %d\n", wrap_f(2), wrap_f(-3));
  return 0;
}
