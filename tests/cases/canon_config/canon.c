#define module canon
#include "mod.h"

int canon_f(void)
{
  int r = ({ int t = 3; t * 2; });
  return r;
}
