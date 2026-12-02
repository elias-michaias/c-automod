#define module MaxI: Monoid
#include <limits.h>
typedef int MaxI_t;
MaxI_t MaxI_empty(void) { return INT_MIN; }
MaxI_t MaxI_append(MaxI_t a, MaxI_t b) { return a > b ? a : b; }
