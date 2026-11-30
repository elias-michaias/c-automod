int printf(const char *fmt, ...);
int twice(int x);
int bump(int x);
int get_counter(void);
int main(void) { printf("%d %d %d\n", twice(4), bump(1), get_counter()); return 0; }
