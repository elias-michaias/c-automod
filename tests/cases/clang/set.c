#define module Set, (O : Ordered) : SetS
#include "mod.h" // IWYU pragma: keep
#include <stdlib.h>

struct node {
  struct node *next;
  O_t key;
};

typedef struct node *t;
typedef O_t elem;

int insert(t *s, elem x) {
  t *p = s;
  while (*p && O_compare(&(*p)->key, &x) < 0)
    p = &(*p)->next;
  if (*p && O_compare(&(*p)->key, &x) == 0)
    return 0;
  {
    t n = malloc(sizeof *n);
    if (!n)
      return 0;
    n->key = x;
    n->next = *p;
    *p = n;
  }
  return 1;
}

int size(const t *s) {
  int n = 0;
  t p;
  for (p = *s; p; p = p->next)
    n++;
  return n;
}
