#include <emmintrin.h>
__m128 fa(float *p, __m128 x) {
  __m128 a = _mm_add_ps(x, _mm_loadu_ps(p));
  __m128 b = _mm_shuffle_ps(a, x, 0x1b);
  return _mm_mul_ps(b, _mm_set1_ps(2.0f));
}
__m128i fb(__m128i v, int n) {
  __m128i c = _mm_cmpeq_epi32(v, _mm_set1_epi32(n));
  int m = _mm_movemask_epi8(c);
  __m128i d = _mm_unpacklo_epi8(v, _mm_setzero_si128());
  return _mm_add_epi16(d, _mm_slli_epi32(c, m & 7));
}
double fc(__m128d x) {
  __m128d y = _mm_mul_pd(x, x);
  return _mm_cvtsd_f64(_mm_add_sd(y, _mm_set_sd(1.0)));
}
