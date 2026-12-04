typedef float v4 __attribute__((vector_size(16)));
typedef int v4i __attribute__((vector_size(16)));
typedef short v8s __attribute__((vector_size(16)));
v4 f(v4 a, v4 b, v4i n, v4i m) {
  v4 c = __builtin_shufflevector(a, b, 3, 0, 5, 1);
  v4i d = __builtin_convertvector(a, v4i);
  v4i g = __builtin_elementwise_add_sat(n, m);
  __builtin_nontemporal_store(a, &c);
  v4i h = __builtin_elementwise_max(n, m);
  return c + (v4){1, 2, 3, 4};
}
