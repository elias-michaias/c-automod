#define VEC2_ZERO vec2_make(0, 0)
#ifdef __cplusplus
extern "C" {
#endif
struct Vec2;
typedef struct Vec2 Vec2;
#if !CMOD_EQ(module, vec)
#define AUTOMOD_OK_VEC_0 1
struct Vec2 { int x; int y; };
#endif
/* example/c99/vec.c */
int vec2_norm2(Vec2 v);
int vec2_dot(Vec2 a, Vec2 b);
Vec2 vec2_make(int x, int y);
#ifdef __cplusplus
}
#endif
