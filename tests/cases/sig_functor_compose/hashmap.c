#define module hashmap: Store
#include "mod.h"

// -- private
#define K int
// -- private
#define V float

struct hashmap_cell(K, V) { K key; V val; };
typedef struct hashmap_cell(K, V) hashmap_cell(K, V);
