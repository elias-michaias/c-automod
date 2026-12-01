#define template Table, (K: Ordered, V: Showable)
#include "mod.h" // IWYU pragma: keep
#include <stdlib.h>

struct Table_node {
  struct Table_node *next;
  K_t key;
  V_t val;
};
typedef struct Table_node *Table_t;

int Table_put(Table_t *t, K_t k, V_t v) {
  Table_t *p = t;
  while (*p && K_compare(&(*p)->key, &k) < 0)
    p = &(*p)->next;
  if (*p && K_compare(&(*p)->key, &k) == 0) {
    (*p)->val = v;
    return 0;
  }
  {
    Table_t n = malloc(sizeof *n);
    if (!n)
      return 0;
    n->key = k;
    n->val = v;
    n->next = *p;
    *p = n;
  }
  return 1;
}

int Table_show(const Table_t *t, char *buf, int n) {
  int len = 0;
  Table_t p;
  for (p = *t; p && len < n - 1; p = p->next) {
    len += V_show(&p->val, buf + len, n - len);
    if (p->next && len < n - 1)
      buf[len++] = ' ';
  }
  if (len < n)
    buf[len] = 0;
  return len;
}
