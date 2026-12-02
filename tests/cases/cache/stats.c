#define module stats
#define import (vec, option)
#include "mod.h"
#define template stats, (T: type)
#define T int
// -- private end

/* the first element, or a default: vec_first_ and option_unwrap_or_ infer T from the vector and the option */
T stats_first_or(T)(const struct vec(T) *v, T dflt) {
    struct option(T) o = vec_first_(v);
    return option_unwrap_or_(&o, dflt);
}

/* the average of the elements, as a double: a generic sum of a vector that the dispatch symbol vec_sum_ reads */
double stats_mean(T)(const struct vec(T) *v) {
    if (v->len == 0)
        return 0.0;
    return (double)vec_sum_(v) / v->len;
}
