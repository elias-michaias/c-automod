#define module macros
#include "gnu.h"
#include "mod.h"

unsigned short macros_swap(unsigned short v)
{
  unsigned short r = SWAP16(v);
  int count = COUNT_TO(3);
  return r + count;
}
