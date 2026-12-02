#define module vec
#include "mod.h"
struct vec { int n; };
// -- private begin
int twice(int x) { return 2 * x; }
// -- private end
int push(struct vec *v, int x) { v->n += twice(x) / 2; return v->n; }
int pop(struct vec *v) { v->n -= 1; return v->n; }
