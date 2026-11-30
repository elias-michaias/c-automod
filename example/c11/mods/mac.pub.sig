#line 2 "example/c11/mac.c"
#define BUF_LEN 8
#line 3 "example/c11/mac.c"
#define Status int
#line 4 "example/c11/mac.c"
#define DECL_GET(n) int n##_get(void)
#line 5 "example/c11/mac.c"
#define DEFINE_ADD(T) T add_##T(T x, T y) { return x + y; }
#ifdef __cplusplus
extern "C" {
#endif
struct Buf;
typedef struct Buf Buf;
#if !CMOD_EQ(module, mac)
#define AUTOMOD_OK_MAC_0 1
#line 8 "example/c11/mac.c"
struct Buf { char data[8]; };
#endif
/* example/c11/mac.c */
#line 17 "example/c11/mac.c"
int mac_status(void);
#line 23 "example/c11/mac.c"
int mac_get(void);
#line 27 "example/c11/mac.c"
int add_int(int x,int y);
#ifdef __cplusplus
}
#endif
