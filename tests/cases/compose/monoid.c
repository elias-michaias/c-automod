#define signature Monoid
typedef struct Monoid_t Monoid_t;
Monoid_t Monoid_empty(void);
Monoid_t Monoid_append(Monoid_t a, Monoid_t b);
