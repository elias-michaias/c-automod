#define module assoc
#include "mod.h"
// -- private
#define Key int
// -- private
#define Val float

struct cell(Key, Val) { Val val; Key key; };
typedef struct cell(Key, Val) cell(Key, Val);
