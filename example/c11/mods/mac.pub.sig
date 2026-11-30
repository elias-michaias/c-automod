#define BUF_LEN 8
#define Status int
#define DECL_GET(n) int n##_get(void)
#define DEFINE_ADD(T) T add_##T(T x, T y) { return x + y; }
#ifdef __cplusplus
extern "C" {
#endif
struct Buf;
typedef struct Buf Buf;
#if !CMOD_EQ(module, mac)
#define AUTOMOD_OK_MAC_0 1
struct Buf { char data[8]; };
#endif
/* example/c11/mac.c */
int mac_status(void);
int mac_get(void);
int add_int(int x,int y);
#ifdef __cplusplus
}
#endif
