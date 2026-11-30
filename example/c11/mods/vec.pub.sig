#line 10 "example/c11/vec.c"
/** The zero vector. */
#define VEC2_ZERO vec2_make(0, 0)
#ifdef __cplusplus
extern "C" {
#endif
struct Vec2;
typedef struct Vec2 Vec2;
#if !CMOD_EQ(module, vec)
#define AUTOMOD_OK_VEC_0 1
#line 4 "example/c11/vec.c"
/** A two-dimensional integer vector. */
struct Vec2 { int x; int y; };
#endif
/* example/c11/vec.c */
#line 20 "example/c11/vec.c"
/// Squared length of v.
int vec2_norm2(Vec2 v);
#line 23 "example/c11/vec.c"
int vec2_dot(Vec2 a, Vec2 b);
#line 26 "example/c11/vec.c"
Vec2 vec2_make(int x, int y);
#ifdef __cplusplus
}
#endif
