#define template box, (T: type): Sized
#include "mod.h"
#define T int
struct box(T) { T items[4]; int len; };
typedef struct box(T) box_t;
int box_size(const struct box(T) *b) { return b->len; }
