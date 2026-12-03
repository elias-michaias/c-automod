#define module stmt
#include "mod.h"

static int total;

void stmt_add(int n)
{
  ({ total += n; });
  __extension__ ({
    if (n > 2)
      total += 100;
    else
      total += 1;
  });
  ({ int t = 0; ({ t = 2; }); total += t; });
}

int stmt_get(void)
{
  return total;
}
