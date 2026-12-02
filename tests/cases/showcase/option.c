#define module option
#include "mod.h"
#define template option, (T: type)
#define T int
// -- private end

struct option(T) { int has; T value; };

struct option(T) option_some(T)(T v) {
    struct option(T) o = {1, v};
    return o;
}

struct option(T) option_none(T)(void) {
    struct option(T) o = {0, 0};
    return o;
}

int option_has(T)(const struct option(T) *o) { return o->has; }

T option_get_or(T)(const struct option(T) *o, T fallback) { return o->has ? o->value : fallback; }

/* a callback taking T to produce U: option(T) to option(U) */
struct option(U) option_map(T, U)(const struct option(T) *o, U (*f)(T)) {
    struct option(U) r = {0, 0};
    if (o->has) {
        r.has = 1;
        r.value = f(o->value);
    }
    return r;
}

/* a parametric type of U from a T option and a raw U fallback: option(U) with the value converted, or fallback */
struct option(U) option_from(T, U)(const struct option(T) *o, U fallback) {
    struct option(U) r = {1, fallback};
    if (o->has)
        r.value = (U)o->value;
    return r;
}
