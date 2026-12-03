#include <stdio.h>
#define module run
#define import (flow)
#include "mod.h"

int main(void)
{
  int five = 5;
  printf("%d %d %d %d %d %d\n", flow_if(&five), flow_if(0), flow_while(10), flow_for(10), flow_do(10),
         flow_simple(10));
  return 0;
}
