// clang-format off
#define module run
#define import (app)
#include "mod.h"

int main(void) { 
  return run() == 62 ? 0 : 1; 
}
