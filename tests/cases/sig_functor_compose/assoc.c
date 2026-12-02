#define module assoc: Store
#include "mod.h"

// -- private
#define Key int
// -- private
#define Val float

struct assoc_cell(Key, Val) { Val val; Key key; };
typedef struct assoc_cell(Key, Val) assoc_cell(Key, Val);
