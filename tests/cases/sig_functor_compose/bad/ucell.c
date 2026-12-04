#define module ucell: Store
#include "mod.h"

// -- private
#define K int
// -- private
#define V float

union ucell_cell(K, V) { K key; V val; };
typedef union ucell_cell(K, V) ucell_cell(K, V);
