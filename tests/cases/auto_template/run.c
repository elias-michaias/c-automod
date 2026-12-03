#include <stdio.h>
#define module run
#define import (app)
#include "mod.h"

int main(void) {
  int out[2];
  app_run(out);
  printf("%d %d\n", out[0], out[1]);
  return 0;
}
