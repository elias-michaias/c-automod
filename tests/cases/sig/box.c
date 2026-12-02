#define module box
#include "mod.h"
#define template box, (T: type): Sized
#define T int
struct box(T) { T items[4]; int len; };
typedef struct box(T) box_t;
int box_size(T)(const struct box(T) *b) { return b->len; }
