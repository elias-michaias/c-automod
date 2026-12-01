#if defined(PLATFORM_A)
#define DEFINE_GETTER(n) int n##_get(void) { return 1; }
#else
#define DEFINE_GETTER(n) int n##_get(void) { return 2; }
#endif

DEFINE_GETTER(length)

int length_of(void) { return length_get(); }
int main(void) { return length_of() - 2; }
