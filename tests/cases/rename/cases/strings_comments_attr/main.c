int printf(const char *fmt, ...);
const char *name(void);
int use_it(void);
int main(void) { printf("%s %d\n", name(), use_it()); return 0; }
