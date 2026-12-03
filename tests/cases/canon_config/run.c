#include <stdio.h>
#define module run
#define import (canon)
#include "mod.h"

int main(void)
{
  printf("%d\n", canon_f());
  return 0;
}
