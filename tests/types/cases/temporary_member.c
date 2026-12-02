typedef struct { float v[4]; } F;
F mk(void);
float f(void) { return mk().v[1]; }
