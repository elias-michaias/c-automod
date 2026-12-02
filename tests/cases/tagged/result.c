#define module result
#define import (option)
#include "mod.h"
#include "types.h" // IWYU pragma: keep
#define template result, (T: type, E: type)
#define T int
#define E int
// -- private end

/* the tag names the live variant: Ok holds the value, Err holds the error. The tag is shared by every instance */
enum result_tag { RESULT_OK, RESULT_ERR };

struct result(T, E) {
    enum result_tag tag;
    union { T ok; E err; } as;
};

struct result(T, E) result_ok(T, E)(T v) {
    struct result(T, E) r;
    r.tag = RESULT_OK;
    r.as.ok = v;
    return r;
}

struct result(T, E) result_err(T, E)(E e) {
    struct result(T, E) r;
    r.tag = RESULT_ERR;
    r.as.err = e;
    return r;
}

int result_is_ok(T, E)(const struct result(T, E) *r) { return r->tag == RESULT_OK; }

T result_unwrap_or(T, E)(const struct result(T, E) *r, T fallback) {
    return r->tag == RESULT_OK ? r->as.ok : fallback;
}

/* a callback over the Ok value: Ok(T) to Ok(U), and an Err passes through */
struct result(U, E) result_map(T, E, U)(const struct result(T, E) *r, U (*f)(T)) {
    struct result(U, E) out;
    if (r->tag == RESULT_ERR) {
        out.tag = RESULT_ERR;
        out.as.err = r->as.err;
        return out;
    }
    out.tag = RESULT_OK;
    out.as.ok = f(r->as.ok);
    return out;
}

/* a callback over the Err value: Err(E) to Err(F), and an Ok passes through */
struct result(T, F) result_map_err(T, E, F)(const struct result(T, E) *r, F (*f)(E)) {
    struct result(T, F) out;
    if (r->tag == RESULT_OK) {
        out.tag = RESULT_OK;
        out.as.ok = r->as.ok;
        return out;
    }
    out.tag = RESULT_ERR;
    out.as.err = f(r->as.err);
    return out;
}

/* a callback that returns a result: a chain of fallible steps */
struct result(U, E) result_and_then(T, E, U)(const struct result(T, E) *r, struct result(U, E) (*f)(T)) {
    if (r->tag == RESULT_ERR)
        return result_err(U, E)(r->as.err);
    return f(r->as.ok);
}

/* an option turned into a result: None becomes the given error */
struct result(T, E) result_from_option(T, E)(const struct option(T) *o, E err) {
    if (o->tag == OPTION_SOME)
        return result_ok(T, E)(o->as.some);
    return result_err(T, E)(err);
}
