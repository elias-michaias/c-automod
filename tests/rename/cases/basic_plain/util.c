int twice(int x) { return x * 2; }
static int helper(int x) { return x + 1; }
int bump(int x) { return helper(x) + twice(0); }
int counter = 3;
int get_counter(void) { return counter; }
