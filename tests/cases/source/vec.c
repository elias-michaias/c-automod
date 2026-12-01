#define template vec, (t: type)
#include "mod.h" // IWYU pragma: keep
struct vec { t items[8]; int len; };
int vec_push(struct vec *v, t x) { if (v->len == 8) return 0; v->items[v->len++] = x; return 1; }
int vec_size(const struct vec *v) { return v->len; }

typedef struct vec *vec_ref;
int vec_len2(const vec_ref r) { return r->len; }
