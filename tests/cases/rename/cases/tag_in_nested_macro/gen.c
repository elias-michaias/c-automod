#include <stdio.h>
#define PAIR_LIST typedef struct pair_tag { int a; int b; } pair_t;
#define TYPES_LIST PAIR_LIST

TYPES_LIST

static int sum(const struct pair_tag *q) { return q->a + q->b; }

int main(void) {
  pair_t p = {3, 4};
  printf("%d\n", sum(&p));
  return 0;
}
