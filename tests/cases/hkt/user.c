#define template user, (f: type)
#include "mod.h"

struct user { int filled; f(int) value; };

void user_fill(struct user *s, f(int) v) { s->filled = 1; s->value = v; }
f(int) user_get(const struct user *s) { return s->value; }
