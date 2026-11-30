int printf(const char *fmt, ...);
int size_of(void);
int main(void) { printf("%d\n", size_of() > 0); return 0; }
