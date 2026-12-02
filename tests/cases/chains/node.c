#define module node
#include "mod.h"
#include <stdlib.h>
#include "types.h" // IWYU pragma: keep
#define template node, (T: type)
#define T int
// -- private end

/* a self-referential type: a node points to the next node of the same instance */
struct node(T) { T val; struct node(T) *next; };

struct node(T) *node_cons(T)(T v, struct node(T) *rest) {
    struct node(T) *n = malloc(sizeof *n);
    n->val = v;
    n->next = rest;
    return n;
}

int node_len(T)(const struct node(T) *n) { return n ? 1 + node_len(T)(n->next) : 0; }

T node_sum(T)(const struct node(T) *n) { return n ? n->val + node_sum(T)(n->next) : 0; }

/* recursion through a manual function: each node of T becomes a node of U, by a callback, with the
 * same instance of the same function doing the rest of the list */
struct node(U) *node_map(T, U)(const struct node(T) *n, U (*f)(T)) {
    struct node(U) *r;
    if (!n)
        return 0;
    r = malloc(sizeof *r);
    r->val = f(n->val);
    r->next = node_map(T, U)(n->next, f);
    return r;
}
