#pragma weak f_weak
int f_weak(void) { return 4; }
int call_weak(void) { return f_weak() + 1; }
