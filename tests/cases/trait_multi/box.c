#define template box, (T: type, U: type)
#include "mod.h" // IWYU pragma: keep
#include "trait.h" // IWYU pragma: keep
#define import (Conv)

// -- private
#define T int
// -- private
#define U float
struct box { T v; };

// -- private begin
#define TraitSignature(Self) ConvSig(Self, T, U)
#define ImplSignature(Self) ConvSig(Self, T, U)
#define TraitImplSignature(Self) ConvSig(Self, T, U)
#define For box(T, U)
#define Impl Conv(T, U)
U def(convert) { return (U)self->v; }
#include "trait.h"
#undef TraitSignature
#undef ImplSignature
#undef TraitImplSignature
// -- private end
