#define module Sum: Monoid
typedef int Sum_t;
Sum_t Sum_empty(void) { return 0; }
Sum_t Sum_append(Sum_t a, Sum_t b) { return a + b; }
