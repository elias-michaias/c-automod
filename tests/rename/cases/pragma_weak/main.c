int printf(const char *fmt, ...);
int call_weak(void);
int main(void) { printf("%d\n", call_weak()); return 0; }
