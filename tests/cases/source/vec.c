#define module vec
#include "mod.h" // IWYU pragma: keep
#define template vec, (t: type)
// -- private begin
#define t int   /* for the editor only: every instance replaces t */
// -- private end
struct vec(t) { t items[8]; int len; };
int vec_push(t)(struct vec(t) *v, t x) { if (v->len == 8) return 0; v->items[v->len++] = x; return 1; }
int vec_size(t)(const struct vec(t) *v) { return v->len; }

typedef struct vec(t) *vec_ref;
int vec_len2(const vec_ref r) { return r->len; }
