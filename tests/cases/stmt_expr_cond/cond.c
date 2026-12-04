#define module cond
#include "mod.h"

int cond_and(int *p)
{
  int ok = p && ({ int v = *p; v + 1; });
  return ok;
}

int cond_or(int a)
{
  int r = a || ({ int z = 5; z; });
  return r;
}

int cond_pick(int c, int x)
{
  int v = c ? ({ int t = x * 2; t; }) : 7;
  return v;
}

int cond_else(int c, int x)
{
  return c ? 9 : ({ int u = x; u + 1; });
}
