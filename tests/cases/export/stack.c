#define template stack, (T: type)
#include "mod.h" // IWYU pragma: keep

// -- private
#define T int

struct stack {
  T items[8];
  int len;
};

int stack_push(struct stack *s, T x) {
  if (s->len == 8)
    return 0;
  s->items[s->len++] = x;
  return 1;
}

int stack_size(const struct stack *s) { return s->len; }
