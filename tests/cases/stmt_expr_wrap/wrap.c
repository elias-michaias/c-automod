#define module wrap
#include "mod.h"

int wrap_f(int n)
{
  int r = 0;
  if (n > 0)
    r = 1;
  else r = n + ({ int t = n; t * 2; });
  do r = r + ({ int u = 1; u; }); while (r < 0);
  return r;
}
