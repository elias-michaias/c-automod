#define module store
#define import (Table, IntOrd, Name, Label)
#define export (Names, Labels)
#define Names Table(IntOrd, Name)
#define Labels Table(IntOrd, Label)
#include "mod.h"

int store_names(char *buf, int n) {
  Names_t t = 0;
  Names_put(&t, 3, "three");
  Names_put(&t, 1, "one");
  Names_put(&t, 2, "two");
  return Names_show(&t, buf, n);
}
