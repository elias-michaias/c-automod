typedef float v4 __attribute__((vector_size(16)));
int f(int *p, v4 a, float x) {
  int r = __builtin_constant_p(x + 1);
  _Bool b = __atomic_is_lock_free(4, p);
  return r + b;
}
int g(v4 a, v4 b) { return a[0] < b[0] ? 1 : 0; }
