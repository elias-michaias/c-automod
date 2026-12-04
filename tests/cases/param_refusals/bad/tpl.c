#define module vec
// -- private
#define T int
struct vec(T) { T items[4]; };
int vec_len(T)(const struct vec(T) *v) { return 0; }
