#include <stdio.h>
#define module run
#define import (stmt)
#include "mod.h"

int main(void)
{
  stmt_add(1);
  stmt_add(3);
  printf("%d\n", stmt_get());
  return 0;
}
