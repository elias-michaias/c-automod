int printf(const char *fmt, ...);
int run_cb(void);
int main(void) { printf("%d\n", run_cb()); return 0; }
