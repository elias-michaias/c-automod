#define module vec
#include "module.h"

/** A two-dimensional integer vector. */
struct Vec2 {
    int x;
    int y;
};

/** The zero vector. */
#define VEC2_ZERO vec2_make(0, 0)

// -- private
#define VEC2_SECRET 99

// -- private
static int vec2_bias(void) {
    return VEC2_SECRET - 99;
}

/* uses vec2_dot before it is defined in this file */
/// Squared length of v.
int vec2_norm2(Vec2 v) {
    return vec2_dot(v, v);
}

int vec2_dot(Vec2 a, Vec2 b) {
    return a.x * b.x + a.y * b.y + vec2_bias();
}

/* vec2_make is used by other modules and by math_b.c before this point */
Vec2 vec2_make(int x, int y) {
    Vec2 v;
    v.x = x;
    v.y = y;
    return v;
}
