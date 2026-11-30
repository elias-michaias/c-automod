int limit = 10;
int clamp(int limit) { return limit > 5 ? 5 : limit; }
int use_global(void) { return limit; }
int inner(void) { int limit = 2; { int limit = 3; return limit; } }
int main_value(void) { return clamp(7) + use_global() + inner(); }
