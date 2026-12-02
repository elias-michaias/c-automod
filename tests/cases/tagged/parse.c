#define module parse
#define import (result, option, list)
#include "mod.h"
#include "types.h" // IWYU pragma: keep

/* digits to an int: an empty string or a non-digit is an error */
struct result(int, parse_err_t) parse_digits(const char *s) {
    int n = 0;
    if (!*s)
        return result_err(int, parse_err_t)(PARSE_EMPTY);
    for (; *s; s++) {
        if (*s < '0' || *s > '9')
            return result_err(int, parse_err_t)(PARSE_BAD_CHAR);
        n = n * 10 + (*s - '0');
    }
    return result_ok(int, parse_err_t)(n);
}

/* the ? of Rust, written out: the first error returns at once */
struct result(int, parse_err_t) parse_sum(const char *a, const char *b) {
    struct result(int, parse_err_t) x = parse_digits(a), y;
    if (x.tag == RESULT_ERR)
        return x;
    y = parse_digits(b);
    if (y.tag == RESULT_ERR)
        return y;
    return result_ok(int, parse_err_t)(x.as.ok + y.as.ok);
}

static struct result(int, parse_err_t) positive(int x) {
    if (x > 0)
        return result_ok(int, parse_err_t)(x);
    return result_err(int, parse_err_t)(PARSE_ZERO);
}

/* digits, then a chain: the number must be positive */
struct result(int, parse_err_t) parse_checked(const char *s) {
    struct result(int, parse_err_t) r = parse_digits(s);
    return result_and_then(int, parse_err_t, int)(&r, positive);
}
