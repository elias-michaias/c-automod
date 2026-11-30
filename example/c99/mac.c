#define module mac
#define BUF_LEN 8
#define Status int
#define DECL_GET(n) int n##_get(void)
#define DEFINE_ADD(T) T add_##T(T x, T y) { return x + y; }

#if defined(BUF_LEN) && BUF_LEN > 4
struct Buf {
    char data[BUF_LEN];
};
#else
struct Buf {
    char data[1];
};
#endif

Status mac_status(void) {
    return 0;
}

DECL_GET(mac);

int mac_get(void) {
    return 5;
}

DEFINE_ADD(int)
