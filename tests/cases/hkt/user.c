#define module user
#define import (option)
#include "mod.h"
#define template user, (f: type)
// -- private begin
#define f option   /* for the editor only: every instance replaces f */
// -- private end

struct user(f) { int filled; f(int) value; };

void user_fill(f)(struct user(f) *s, f(int) v) { s->filled = 1; s->value = v; }
f(int) user_get(f)(const struct user(f) *s) { return s->value; }
