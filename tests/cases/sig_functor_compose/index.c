#define module Index, (S: Store)
#include "mod.h"

// -- private
int Index_total(void) {
    S_cell(int, float) c;
    c.key = 2;
    c.val = 1.5f;
    return c.key + (int)c.val;
}
