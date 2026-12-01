#define template vec, (T: type)
#include "mod.h" // IWYU pragma: keep
#include "trait.h" // IWYU pragma: keep
#include "measurable.h" // IWYU pragma: keep

// -- private
#define T int
struct vec(T) { T items[16]; int len; };

// -- private begin
#define For vec(T)
#define Impl Measurable
int def(get_length) { return self->len; }
#include "trait.h"
// -- private end
