typedef float v4f __attribute__((vector_size(16)));
typedef int v4i __attribute__((vector_size(16)));
typedef long long v2l __attribute__((vector_size(16)));
typedef unsigned char v16c __attribute__((vector_size(16)));
v4f f(v4f a, v4f b, float s, int n) {
  v4f c = a + b;
  c = a * s;
  c = s - a;
  v4i m = a == b;
  float e = a[1];
  c[n] = e;
  v2l q = (v2l)c;
  v4f d = -a + (v4f){1, 2, 3, 4};
  c = a;
  c += 2;
  return c;
}
