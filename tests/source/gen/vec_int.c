#line 1 "/home/elias/Projects/c-automod/tests/source/vec.c" /* automod: instance for mod.h, generated: do not edit */
#define module vec_int
#include "../mod.h" // IWYU pragma: keep
struct vec_int { int items[8]; int len; };
int vec_int_push(struct vec_int *v, int x) { if (v->len == 8) return 0; v->items[v->len++] = x; return 1; }
int vec_int_size(const struct vec_int *v) { return v->len; }

typedef struct vec_int *vec_int_ref;
int vec_int_len2(const vec_int_ref r) { return r->len; }
