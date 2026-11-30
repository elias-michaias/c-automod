#define DECL_GET(n) int n##_get(void)
#define DEFINE_ADD(T) T add_##T(T x, T y) { return x + y; }
DECL_GET(mac);
int mac_get(void) { return 5; }
DEFINE_ADD(int)
int run_macro(void) { return mac_get() + add_int(1, 2); }
