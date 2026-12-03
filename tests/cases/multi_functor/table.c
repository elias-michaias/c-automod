#define module Table, (K: Ordered, V: Showable)
#include "mod.h" // IWYU pragma: keep
#include <stdlib.h>

struct node {
  struct node *next;
  K_t key;
  V_t val;
};
typedef struct node *t;

int put(t *s, K_t k, V_t v) {
  t *p = s;
  while (*p && K_compare(&(*p)->key, &k) < 0)
    p = &(*p)->next;
  if (*p && K_compare(&(*p)->key, &k) == 0) {
    (*p)->val = v;
    return 0;
  }
  {
    t n = malloc(sizeof *n);
    if (!n)
      return 0;
    n->key = k;
    n->val = v;
    n->next = *p;
    *p = n;
  }
  return 1;
}

int show(const t *s, char *buf, int n) {
  int len = 0;
  t p;
  for (p = *s; p && len < n - 1; p = p->next) {
    len += V_show(&p->val, buf + len, n - len);
    if (p->next && len < n - 1)
      buf[len++] = ' ';
  }
  if (len < n)
    buf[len] = 0;
  return len;
}
