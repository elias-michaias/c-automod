#define template box, (T: type): Sized
#define T int
struct box { T items[4]; int len; };
typedef struct box box_t;
int box_size(const struct box *b) { return b->len; }
