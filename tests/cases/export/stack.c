#define module stack
#include "mod.h" // IWYU pragma: keep
#define template stack, (T: type)

// -- private
#define T int

struct stack(T) {
  T items[8];
  int len;
};

int stack_push(T)(struct stack(T) *s, T x) {
  if (s->len == 8)
    return 0;
  s->items[s->len++] = x;
  return 1;
}

int stack_size(T)(const struct stack(T) *s) { return s->len; }
