// clang-format off
#include "types.h" // IWYU pragma: keep
#define module foo
#define import (vec)
#include "mod.h"

vec(float) do_foo() { 
  return (vec(float)){0}; 
}
