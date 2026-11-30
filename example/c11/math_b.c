#define module math
#define import (vec)
#include "module.h"

int math_g(void) {
    return magnitude2(vec2_make(3, 4));
}

int magnitude2(struct Vec2 v) {
    return vec2_norm2(v);
}
