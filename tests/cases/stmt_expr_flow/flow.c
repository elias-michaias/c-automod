#define module flow
#include "mod.h"

int flow_if(int *p)
{
  if (p && ({ int v = *p; v > 2; }))
    return 1;
  if (({ int q = 4; q; }) > 3)
    return 2;
  return 0;
}

int flow_while(int n)
{
  int i = 0, sum = 0;
  while (i < n && ({ int lim = 3; i < lim; }))
  {
    if (i == 1) {
      i++;
      continue;
    }
    sum += i;
    i++;
  }
  return sum;
}

int flow_for(int n)
{
  int k, acc = 0;
  for (k = 0; k < n && ({ int bound = 5; k < bound; }); k++) {
    if (k == 2)
      continue;
    acc += k;
  }
  return acc;
}

int flow_do(int n)
{
  int c = 0;
  do {
    c++;
    if (c == 2)
      continue;
  } while (c < n && ({ int t = 3; c < t; }));
  return c;
}

int flow_simple(int n)
{
  int i = 0;
  while (i < n && ({ int m = 4; i < m; }))
    i++;
  return i;
}
