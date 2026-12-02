#define module wrapped
#define import (vec, option, wrap)
#include "mod.h"
#include "types.h" // IWYU pragma: keep
#define template wrapped, (T: type)
#define T int
// -- private end

/* a type of two of the above: a wrap(T), which holds a vec(T), and an option(T), so one instance needs three */
struct wrapped(T) { struct wrap(T) w; struct option(T) o; };

struct wrapped(T) wrapped_make(T)(T x) {
    struct wrapped(T) r;
    r.w = wrap_of(T)(x);
    r.o = option_some(T)(x * 2);
    return r;
}

/* a callback from T to U, over every part: the copy makes wrap(U) and option(U), which make vec(U) */
struct wrapped(U) wrapped_map(T, U)(const struct wrapped(T) *w, U (*f)(T)) {
    struct wrapped(U) r;
    r.w = wrap_of(U)(f(vec_get(T)(&w->w.items, 0)));
    r.o = option_some(U)(f(w->o.value));
    return r;
}
