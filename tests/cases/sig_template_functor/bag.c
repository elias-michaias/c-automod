#define module Bag, (C: Container)
#include "mod.h"

// -- private
int total(void) {
    C_box(int) b = {2};
    return b.item + 3;
}
