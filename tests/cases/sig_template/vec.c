#define module vec: Container
// -- private
#define T int
struct vec_box(T) { T item; };
typedef struct vec_box(T) vec_box(T);
