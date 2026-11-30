#define module app
#define import (store)
#include "mod.h"
#include <stdio.h>

int main(void) {
  char buf[64];
  Names_t n = 0;
  Labels_t l = 0;
  Names_put(&n, 2, "two");
  Names_put(&n, 1, "one");
  Labels_put(&l, 9, 90);
  Labels_put(&l, 4, 40);
  Names_show(&n, buf, sizeof buf);
  printf("%s\n", buf);
  Labels_show(&l, buf, sizeof buf);
  printf("%s\n", buf);
  store_names(buf, sizeof buf);
  printf("%s\n", buf);
  return 0;
}
