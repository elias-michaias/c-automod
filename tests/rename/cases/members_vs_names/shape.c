struct shape { int len; int (*cb)(int); };
int len(const struct shape *s) { return s->len; }
int cb(int x) { return x + 1; }
int measure(struct shape *s) { return len(s) + s->cb(s->len); }
void init(struct shape *s) { struct shape t = { .len = 2, .cb = cb }; *s = t; }
int run_it(void) { struct shape s; init(&s); return measure(&s); }
