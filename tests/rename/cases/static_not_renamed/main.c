int printf(const char *fmt, ...);
int a_val(void);
int b_val(void);
int main(void) { printf("%d\n", a_val() + b_val() * 10); return 0; }
