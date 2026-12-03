#define module nest
#include "mod.h"

int nest_outer(int n)
{
  int r = n + ({ int a = n; a + ({ int b = 2; b * 3; }); });
  return r;
}

int nest_elif(int n)
{
  int r = 0;
  if (n < 0)
    r = 1;
  else if (n > 5 && ({ int t = n * 2; t > 12; }))
    r = 2;
  else
    r = 3;
  return r;
}
