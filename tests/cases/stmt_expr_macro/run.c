#include <stdio.h>
#define module run
#define import (macros)
#include "mod.h"

int main(void)
{
  printf("%d\n", macros_swap(0x1234));
  return 0;
}
