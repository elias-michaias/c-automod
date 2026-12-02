#define module Strs: Monoid
typedef int Strs_t;
Strs_t Strs_empty(void) { return 0; }
Strs_t Strs_append(Strs_t a) { return a; }
