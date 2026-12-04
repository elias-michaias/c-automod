#define module vec
// -- private
#define T int
struct vec(T) { T items[4]; };
#define vec(T) vec_##T
int helper(void) { return 0; }
