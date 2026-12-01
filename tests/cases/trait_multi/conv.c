#define module Conv
#include "mod.h" // IWYU pragma: keep
#define template Conv, (From: type, To: type)
#include "trait.h" // IWYU pragma: keep

// -- private
#define ConvSig(Self, A, B) required(Self, B, convert)
// -- private
#define From int
// -- private
#define To float
// -- private begin
#define TraitSignature(Self) ConvSig(Self, From, To)
#define ImplSignature(Self) ConvSig(Self, From, To)
#define TraitImplSignature(Self) ConvSig(Self, From, To)
#define Trait Conv(From, To)
#include "trait.h"
#undef Trait
#undef TraitSignature
#undef ImplSignature
#undef TraitImplSignature
// -- private end
