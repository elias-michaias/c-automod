int printf(const char *fmt, ...);
int run_macro(void);
int main(void) { printf("%d\n", run_macro()); return 0; }
