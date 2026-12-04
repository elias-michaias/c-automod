#define module value
#include "mod.h"

int value_pair(int n)
{
  int r = ({ int t = n; t + 1; });
  int q = (({ char c = 'a'; c; }));
  ({ r += 1; });
  return ({ int u = r + q; u * 2; });
}

int value_guard(int *p)
{
  int ok = ({ int v = *p; if (v < 0) v = 0; v; });
  if (ok)
    return ({ int w = ok; w; });
  return 0;
}
