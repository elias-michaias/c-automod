#define module app
#define import (result, option, list, parse)
#include "mod.h"
#include "types.h" // IWYU pragma: keep

static int twice(int x) { return x * 2; }
static int is_big(int x) { return x > 10; }
static int is_huge(int x) { return x > 100; }
static int code_of(parse_err_t e) { return (int)e / 10; }

static struct option(int) half_even(int x) {
    if (x % 2)
        return option_none(int)();
    return option_some(int)(x / 2);
}

/* the match of Rust, written as a switch on the tag: each variant has its own arm */
static int handle(const struct result(int, parse_err_t) *r) {
    switch (r->tag) {
    case RESULT_OK:
        return r->as.ok;
    case RESULT_ERR:
        return -(int)r->as.err;
    }
    return 0;
}

/* every call written with its explicit type arguments */
int app_explicit(int *r) {
    struct result(int, parse_err_t) a, b, c, s, ok42, m;
    struct result(int, int) mapped_err;
    struct option(int) found, none, halved, doubled;
    struct list(int) *l;
    struct result(int, parse_err_t) from;
    a = parse_digits("123");
    b = parse_digits("7x");
    c = parse_digits("");
    r[0] = result_is_ok(int, parse_err_t)(&a);
    r[1] = result_unwrap_or(int, parse_err_t)(&a, 0);
    r[2] = (int)b.as.err;
    r[3] = (int)c.as.err;
    s = parse_sum("12", "30");
    r[4] = result_unwrap_or(int, parse_err_t)(&s, -1);
    s = parse_sum("12", "x");
    r[5] = (int)s.as.err;
    ok42 = result_ok(int, parse_err_t)(42);
    m = result_map(int, parse_err_t, int)(&ok42, twice);
    r[6] = m.as.ok;
    mapped_err = result_map_err(int, parse_err_t, int)(&c, code_of);
    r[7] = mapped_err.as.err;
    s = parse_checked("5");
    r[8] = s.as.ok;
    s = parse_checked("0");
    r[9] = (int)s.as.err;
    l = list_cons(int)(3, list_cons(int)(8, list_cons(int)(12, 0)));
    r[10] = list_len(int)(l);
    found = list_find(int)(l, is_big);
    r[11] = option_unwrap_or(int)(&found, -1);
    none = list_find(int)(l, is_huge);
    r[12] = option_unwrap_or(int)(&none, -1);
    halved = option_and_then(int, int)(&found, half_even);
    r[13] = option_unwrap_or(int)(&halved, -1);
    from = result_from_option(int, parse_err_t)(&none, PARSE_EMPTY);
    r[14] = (int)from.as.err;
    r[15] = result_unwrap_or(int, parse_err_t)(&from, 99);
    doubled = option_map(int, int)(&found, twice);
    r[16] = option_unwrap_or(int)(&doubled, -1);
    r[17] = handle(&c);
    r[18] = handle(&ok42);
    {
        struct option(int) some = option_some(int)(21), none2 = option_none(int)();
        struct result(int, parse_err_t) okv = result_ok(int, parse_err_t)(7);
        struct result(int, parse_err_t) errv = result_err(int, parse_err_t)((parse_err_t)PARSE_BAD_CHAR);
        struct result(int, parse_err_t) fromv = result_from_option(int, parse_err_t)(&none2, (parse_err_t)PARSE_ZERO);
        r[19] = option_unwrap_or(int)(&some, 0);
        r[20] = option_is_some(int)(&none2);
        r[21] = result_unwrap_or(int, parse_err_t)(&okv, 0);
        r[22] = (int)errv.as.err;
        r[23] = (int)fromv.as.err;
    }
    return 24;
}

#if !AUTOMOD_CONFIG_DISPATCH_OFF
/* the same calls through the dispatch symbols, which read the types from the arguments */
int app_dispatch(int *r) {
    struct result(int, parse_err_t) a, b, c, s, ok42, m;
    struct result(int, int) mapped_err;
    struct option(int) found, none, halved, doubled;
    struct list(int) *l;
    struct result(int, parse_err_t) from;
    a = parse_digits("123");
    b = parse_digits("7x");
    c = parse_digits("");
    r[0] = result_is_ok_(&a);
    r[1] = result_unwrap_or_(&a, 0);
    r[2] = (int)b.as.err;
    r[3] = (int)c.as.err;
    s = parse_sum("12", "30");
    r[4] = result_unwrap_or_(&s, -1);
    s = parse_sum("12", "x");
    r[5] = (int)s.as.err;
    ok42 = result_ok(int, parse_err_t)(42);
    m = result_map_(&ok42, twice);
    r[6] = m.as.ok;
    mapped_err = result_map_err_(&c, code_of);
    r[7] = mapped_err.as.err;
    s = parse_checked("5");
    r[8] = s.as.ok;
    s = parse_checked("0");
    r[9] = (int)s.as.err;
    l = list_cons(int)(3, list_cons(int)(8, list_cons(int)(12, 0)));
    r[10] = list_len_(l);
    found = list_find_(l, is_big);
    r[11] = option_unwrap_or_(&found, -1);
    none = list_find(int)(l, is_huge);
    r[12] = option_unwrap_or_(&none, -1);
    halved = option_and_then(int, int)(&found, half_even);
    r[13] = option_unwrap_or_(&halved, -1);
    from = result_from_option(int, parse_err_t)(&none, PARSE_EMPTY);
    r[14] = (int)from.as.err;
    r[15] = result_unwrap_or_(&from, 99);
    doubled = option_map_(&found, twice);
    r[16] = option_unwrap_or_(&doubled, -1);
    r[17] = handle(&c);
    r[18] = handle(&ok42);
    {
        struct option(int) some = option_some_(21), none2 = option_none_(int)();
        struct result(int, parse_err_t) okv = result_ok_(parse_err_t)(7);
        struct result(int, parse_err_t) errv = result_err_(int)((parse_err_t)PARSE_BAD_CHAR);
        struct result(int, parse_err_t) fromv = result_from_option_(&none2, (parse_err_t)PARSE_ZERO);
        r[19] = option_unwrap_or_(&some, 0);
        r[20] = option_is_some_(&none2);
        r[21] = result_unwrap_or_(&okv, 0);
        r[22] = (int)errv.as.err;
        r[23] = (int)fromv.as.err;
    }
    return 24;
}
#endif
