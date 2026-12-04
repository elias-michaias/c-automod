#define module app
#define import (Bag, plain)
#define PlainBag Bag(plain)
#include "mod.h"

int main(void) {
    return PlainBag_total();
}
