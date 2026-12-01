#define module vec
#define import (Into)
#include "mod.h" // IWYU pragma: keep
#define template vec, (T: type)
#include "trait.h" // IWYU pragma: keep

// -- private
#define T int
struct vec(T) { T items[16]; int len; };

// -- private begin
#define TraitSignature(Self) IntoSignature(Self, T)
#define ImplSignature(Self) IntoSignature(Self, T)
#define TraitImplSignature(Self) IntoSignature(Self, T)
#define For vec(T)
#define Impl Into(T)
T def(into) { return (T)self->len; }
#include "trait.h"
#undef TraitSignature
#undef ImplSignature
#undef TraitImplSignature
// -- private end
