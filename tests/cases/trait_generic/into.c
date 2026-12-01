#define module Into
#include "mod.h" // IWYU pragma: keep
#define template Into, (T: type)
#include "trait.h" // IWYU pragma: keep

// -- private
#define T int
// -- private begin
#define IntoSignature(Self, U) required(Self, U, into)
#define TraitSignature(Self) IntoSignature(Self, T)
#define ImplSignature(Self) IntoSignature(Self, T)
#define TraitImplSignature(Self) IntoSignature(Self, T)
#define Trait Into(T)
#include "trait.h"
#undef Trait
#undef TraitSignature
#undef ImplSignature
#undef TraitImplSignature
// -- private end
