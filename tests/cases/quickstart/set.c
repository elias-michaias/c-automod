/* set.c */
#define template Set, (O: Ordered)
#include "mod.h"
#include <stdlib.h>

struct Set_node {
    struct Set_node *next;
    O_t key;
};
typedef struct Set_node *Set_t;
typedef O_t Set_elem;

int Set_insert(Set_t *s, Set_elem x) {
    Set_t *p = s;
    while (*p && O_compare(&(*p)->key, &x) < 0)
        p = &(*p)->next;
    if (*p && O_compare(&(*p)->key, &x) == 0)
        return 0;
    {
        Set_t n = malloc(sizeof *n);
        if (!n)
            return 0;
        n->key = x;
        n->next = *p;
        *p = n;
    }
    return 1;
}

int Set_size(const Set_t *s) {
    int n = 0;
    Set_t p;
    for (p = *s; p; p = p->next)
        n++;
    return n;
}

void Set_clear(Set_t *s) {
    while (*s) {
        Set_t next = (*s)->next;
        free(*s);
        *s = next;
    }
}
