#define module option
#include "mod.h"
#define template option, (T: type)
#define T int
// -- private end

/* the tag names the live variant: Some holds a value, None holds nothing */
enum option_tag { OPTION_SOME, OPTION_NONE };

struct option(T) {
    enum option_tag tag;
    union { T some; } as;
};

struct option(T) option_some(T)(T v) {
    struct option(T) o;
    o.tag = OPTION_SOME;
    o.as.some = v;
    return o;
}

struct option(T) option_none(T)(void) {
    struct option(T) o;
    o.tag = OPTION_NONE;
    return o;
}

int option_is_some(T)(const struct option(T) *o) { return o->tag == OPTION_SOME; }

T option_unwrap_or(T)(const struct option(T) *o, T fallback) {
    return o->tag == OPTION_SOME ? o->as.some : fallback;
}

/* a callback from T to U: Some maps through f, None stays None */
struct option(U) option_map(T, U)(const struct option(T) *o, U (*f)(T)) {
    struct option(U) r;
    r.tag = OPTION_NONE;
    if (o->tag == OPTION_SOME) {
        r.tag = OPTION_SOME;
        r.as.some = f(o->as.some);
    }
    return r;
}

/* a callback that returns an option: the chain of two fallible steps, Rust's and_then */
struct option(U) option_and_then(T, U)(const struct option(T) *o, struct option(U) (*f)(T)) {
    if (o->tag == OPTION_SOME)
        return f(o->as.some);
    return option_none(U)();
}
