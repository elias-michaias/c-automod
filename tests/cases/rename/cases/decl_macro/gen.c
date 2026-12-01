#if defined(PLATFORM_A)
#define API(t) t
#elif defined(PLATFORM_B)
#define API(t) t
#else
#define API(t) t
#endif

API(int) sum(int a, int b);
API(int) sum(int a, int b) { return a + b; }

static API(int) hidden(void) { return 3; }

int run(void) { return sum(1, 2) + hidden(); }
