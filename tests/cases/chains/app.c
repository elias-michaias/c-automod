#define module app
#define import (vec, option, node, stack, wrap, wrapped)
#include "mod.h"
#include "types.h" // IWYU pragma: keep

static float half_i(int x) { return x / 2.0f; }

/* every call written with its explicit type arguments; top_t is the alias for int */
int app_explicit(int *r) {
    struct wrapped(top_t) wm;
    struct wrapped(float) mapped;
    struct node(top_t) *head;
    struct node(float) *fl;
    struct stack(top_t) s = {0, 0};
    struct option(top_t) popped;
    wm = wrapped_make(top_t)(7);
    mapped = wrapped_map(top_t, float)(&wm, half_i);
    head = node_cons(top_t)(1, node_cons(top_t)(2, node_cons(top_t)(3, 0)));
    fl = node_map(top_t, float)(head, half_i);
    stack_push(top_t)(&s, 4);
    stack_push(top_t)(&s, 9);
    popped = stack_pop(top_t)(&s);
    r[0] = wrap_count(top_t)(&wm.w);
    r[1] = wm.o.value;
    r[2] = wrap_count(float)(&mapped.w);
    r[3] = (int)(vec_get(float)(&mapped.w.items, 0) * 2);
    r[4] = (int)mapped.o.value;
    r[5] = node_len(top_t)(head);
    r[6] = node_sum(top_t)(head);
    r[7] = (int)(node_sum(float)(fl) * 2);
    r[8] = popped.value;
    r[9] = s.n;
    r[10] = node_len(float)(fl);
    {
        /* the same underlying type under two names: two instances, one of them made from int, one from the alias */
        struct wrap(int) wi = wrap_of(int)(5);
        struct wrap(base_t) wb = wrap_of(base_t)(6);
        r[11] = wrap_count(int)(&wi) + wrap_count(base_t)(&wb) * 10 + wb.first.value;
    }
    return 12;
}

#if !AUTOMOD_CONFIG_DISPATCH_OFF
/* the same, through the dispatch symbols, which read the types from the arguments */
int app_dispatch(int *r) {
    struct wrapped(top_t) wm;
    struct wrapped(float) mapped;
    struct node(top_t) *head;
    struct node(float) *fl;
    struct stack(top_t) s = {0, 0};
    struct option(top_t) popped;
    wm = wrapped_make(top_t)(7);
    mapped = wrapped_map_(&wm, half_i);
    head = node_cons(top_t)(1, node_cons(top_t)(2, node_cons(top_t)(3, 0)));
    fl = node_map_(head, half_i);
    stack_push(top_t)(&s, 4);
    stack_push(top_t)(&s, 9);
    popped = stack_pop_(&s);
    r[0] = wrap_count_(&wm.w);
    r[1] = wm.o.value;
    r[2] = wrap_count_(&mapped.w);
    r[3] = (int)(vec_get_(&mapped.w.items, 0) * 2);
    r[4] = (int)mapped.o.value;
    r[5] = node_len_(head);
    r[6] = node_sum_(head);
    r[7] = (int)(node_sum_(fl) * 2);
    r[8] = popped.value;
    r[9] = s.n;
    r[10] = node_len_(fl);
    {
        struct wrap(int) wi = wrap_of(int)(5);
        struct wrap(base_t) wb = wrap_of(base_t)(6);
        r[11] = wrap_count_(&wi) + wrap_count_(&wb) * 10 + wb.first.value;
    }
    return 12;
}
#endif
