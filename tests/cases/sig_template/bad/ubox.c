#define module ubox: Container
// -- private
#define T int
union ubox_box(T) { T item; };
typedef union ubox_box(T) ubox_box(T);
